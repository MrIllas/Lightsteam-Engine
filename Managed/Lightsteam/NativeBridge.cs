using System.Buffers;
using System.Buffers.Binary;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Lightsteam;

internal static unsafe partial class NativeBridge
{
    // Mirrors ScriptAPI.h. The host owns the table and frame memory.
    [StructLayout(LayoutKind.Sequential)]
    internal struct Api
    {
        public delegate* unmanaged[Cdecl]<byte*,int,int*,byte*> Command;
        public delegate* unmanaged[Cdecl]<byte*,int,ulong> Lookup;
        public delegate* unmanaged[Cdecl]<ulong,int> Alive;
        public delegate* unmanaged[Cdecl]<ulong*,byte*,int,void> Eligibility;
        public delegate* unmanaged[Cdecl]<ulong,int,int,float*,int> Pose;
        public delegate* unmanaged[Cdecl]<RayQuery*,RayResult**,int> Cast;
        public delegate* unmanaged[Cdecl]<ulong,byte*,int,float*,int> Project;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct Frame
    {
        public float Delta,Elapsed,Wheel;
        public int Tick,GameGizmos,Number,Width,Height;
        public fixed byte Keys[512];
        public fixed byte Mouse[6];
    }

    [ThreadStatic] static Api* api;
    [ThreadStatic] static Frame* frame;
    internal static Api* Native => api!=null ? api : throw new InvalidOperationException("Engine access requires an active engine thread callback.");
    internal static ulong Lookup(string id)
    {
        int length=Encoding.UTF8.GetByteCount(id);
        Span<byte> bytes=length<=256 ? stackalloc byte[length] : new byte[length];
        Encoding.UTF8.GetBytes(id,bytes);
        fixed(byte* ptr=bytes) return Native->Lookup(ptr,length);
    }
    internal static int Button(int code,bool mouse)
    {
        if (code<1 || code>=(mouse?6:512)) throw new InvalidOperationException("Invalid input code");
        if (frame==null) return (int)Call(mouse?"mouse":"key",value:code);
        // Interactive gizmos can consume the left button during this callback.
        if (mouse && code==1 && frame->Mouse[1]==byte.MaxValue)
            frame->Mouse[1]=(byte)(int)Call("mouse",value:1);
        return mouse ? frame->Mouse[code] : frame->Keys[code];
    }
    internal static int FrameNumber => frame!=null ? frame->Number : (int)Call("player","","frame");
    internal static int Width => frame!=null && frame->Width>0 ? frame->Width : (int)Call("player","","width");
    internal static int Height => frame!=null && frame->Height>0 ? frame->Height : (int)Call("player","","height");
    [ThreadStatic] static Vector2? pointer,motion;
    internal static Vector2 Mouse(bool delta)
    {
        ref var sample=ref (delta ? ref motion : ref pointer);
        if (frame!=null && sample.HasValue) return sample.Value;
        var point=Call(delta?"motion":"pointer").Deserialize<Vector2>();
        if (frame!=null) sample=point;
        return point;
    }
    internal static float WheelDelta => frame!=null ? frame->Wheel : (float)Call("wheel");

    // Variable-sized commands use the MessagePack subset supported by the native dispatcher.
    [ThreadStatic] static ArrayBufferWriter<byte> buffer;
    static Span<byte> Reserve(int count)
    {
        var result=buffer.GetSpan(count)[..count];
        buffer.Advance(count);
        return result;
    }
    static void Header(byte tag,int size)
    {
        var bytes=Reserve(5);
        bytes[0]=tag;
        BinaryPrimitives.WriteInt32BigEndian(bytes[1..],size);
    }
    static void WriteText(string value)
    {
        int count=Encoding.UTF8.GetByteCount(value);
        Header(0xdb,count);
        Encoding.UTF8.GetBytes(value,Reserve(count));
    }
    static void Write(JsonNode node)
    {
        if (node==null) { Reserve(1)[0]=0xc0; return; }
        if (node is JsonArray array) {
            Header(0xdd,array.Count);
            foreach (var item in array) Write(item);
        } else if (node is JsonObject map) {
            Header(0xdf,map.Count);
            foreach (var (name,item) in map) { WriteText(name); Write(item); }
        } else {
            var v=node.AsValue();
            if (v.TryGetValue<byte[]>(out var bytes)) {
                Header(0xc6,bytes.Length);
                bytes.CopyTo(Reserve(bytes.Length));
            } else if (v.TryGetValue<string>(out var s)) WriteText(s);
            else if (v.TryGetValue<bool>(out var b)) Reserve(1)[0]=b?(byte)0xc3:(byte)0xc2;
            else if (v.TryGetValue<int>(out int i)) Header(0xd2,i);
            else if (!v.TryGetValue<JsonElement>(out _) && v.TryGetValue<float>(out var scalar)) {
                if (!float.IsFinite(scalar)) throw new ArgumentException("Expected a finite value.");
                Header(0xca,BitConverter.SingleToInt32Bits(scalar));
            }
            else {
                var e=v.TryGetValue<JsonElement>(out var elem) ? elem : JsonSerializer.SerializeToElement(v);
                var number=Reserve(9);
                if (e.TryGetInt64(out long signed)) {
                    number[0]=0xd3;
                    BinaryPrimitives.WriteInt64BigEndian(number[1..],signed);
                } else if (e.TryGetUInt64(out ulong unsigned)) {
                    number[0]=0xcf;
                    BinaryPrimitives.WriteUInt64BigEndian(number[1..],unsigned);
                } else {
                    number[0]=0xcb;
                    BinaryPrimitives.WriteDoubleBigEndian(number[1..],e.GetDouble());
                }
            }
        }
    }

    ref struct Reader(ReadOnlySpan<byte> data)
    {
        ReadOnlySpan<byte> rest=data;
        ReadOnlySpan<byte> Take(int length)
        {
            var item=rest[..length];
            rest=rest[length..];
            return item;
        }
        int Count(byte code) => code switch {
            0xd9 => Take(1)[0],
            0xda or 0xdc or 0xde => BinaryPrimitives.ReadUInt16BigEndian(Take(2)),
            _ => BinaryPrimitives.ReadInt32BigEndian(Take(4))
        };
        string ReadText(byte tag)
        {
            if (tag is not (>=0xa0 and <=0xbf or 0xd9 or 0xda or 0xdb))
                throw new InvalidDataException("Expected a text value");
            return Encoding.UTF8.GetString(Take(tag<0xc0?tag&31:Count(tag)));
        }
        public GameObject[] Objects()
        {
            byte tag=rest[0];
            if (tag is not (>=0x90 and <=0x9f or 0xdc or 0xdd)) {
                CheckReply(Read());
                throw new InvalidDataException("Expected object IDs");
            }
            Take(1);
            var results=new GameObject[tag<0xc0?tag&15:Count(tag)];
            for (int i=0;i<results.Length;i++) results[i]=GameObject.From(ReadText(Take(1)[0]));
            return results;
        }
        public JsonNode Read()
        {
            byte tag=Take(1)[0];
            if (tag<=0x7f) return (int)tag;
            if (tag>=0xe0) return (int)(sbyte)tag;
            if (tag is >=0xa0 and <=0xbf or 0xd9 or 0xda or 0xdb)
                return ReadText(tag);
            if (tag is >=0x90 and <=0x9f or 0xdc or 0xdd) {
                int n=tag<0xc0?tag&15:Count(tag);
                var array=new JsonArray();
                for(int i=0;i<n;++i) array.Add(Read());
                return array;
            }
            if (tag is >=0x80 and <=0x8f or 0xde or 0xdf) {
                int n=tag<0xc0?tag&15:Count(tag);
                var map=new JsonObject();
                for(int i=0;i<n;++i) { var key=(string)Read(); map[key]=Read(); }
                return map;
            }
            return tag switch {
                0xc0 => null, 0xc2 => false, 0xc3 => true,
                0xca => BinaryPrimitives.ReadSingleBigEndian(Take(4)),
                0xcb => JsonValue.Create(JsonSerializer.SerializeToElement(BinaryPrimitives.ReadDoubleBigEndian(Take(8)))),
                0xcc => (int)Take(1)[0],
                0xcd => (int)BinaryPrimitives.ReadUInt16BigEndian(Take(2)),
                0xce => JsonValue.Create(JsonSerializer.SerializeToElement(BinaryPrimitives.ReadUInt32BigEndian(Take(4)))),
                0xcf => BinaryPrimitives.ReadUInt64BigEndian(Take(8)),
                0xd0 => (int)(sbyte)Take(1)[0],
                0xd1 => (int)BinaryPrimitives.ReadInt16BigEndian(Take(2)),
                0xd2 => BinaryPrimitives.ReadInt32BigEndian(Take(4)),
                0xd3 => BinaryPrimitives.ReadInt64BigEndian(Take(8)),
                _ => throw new InvalidDataException("Unexpected native reply")
            };
        }
    }

    static Reader Send(string op,string id,string key,JsonNode value)
    {
        var table=Native;
        buffer??=new();
        buffer.ResetWrittenCount();
        Reserve(1)[0]=0x84;
        WriteText("op"); WriteText(op);
        WriteText("id"); WriteText(id);
        WriteText("key"); WriteText(key);
        WriteText("value"); Write(value);
        fixed(byte* request=buffer.WrittenSpan) {
            int length;
            var ptr=table->Command(request,buffer.WrittenCount,&length);
            return new Reader(new ReadOnlySpan<byte>(ptr,length));
        }
    }

    static void CheckReply(JsonNode reply)
    {
        if (reply is JsonObject o && o.ContainsKey("error")) throw new InvalidOperationException((string)o["error"]);
    }

    internal static GameObject[] ObjectList(string op,string id,string key="") => Send(op,id,key,null).Objects();

    internal static JsonNode Call(string op,string id="",string key="",JsonNode value=null)
    {
        var reply=Send(op,id,key,value).Read();
        CheckReply(reply);
        if (op=="player" && value!=null) pointer=motion=null;
        if (value!=null && op is "active" or "enabled") Session.DirtyEligibility();
        if (frame!=null && op=="player" && value!=null && key is "resolution" or "fullscreen")
            frame->Width=frame->Height=0;
        if (frame!=null && op=="gizmoHandle" && frame->Mouse[1]!=0) frame->Mouse[1]=byte.MaxValue;
        return reply;
    }
}
