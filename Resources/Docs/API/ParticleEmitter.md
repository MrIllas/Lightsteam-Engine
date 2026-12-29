# ParticleEmitter

Use `gameObject.GetComponent<ParticleEmitter>().Emit()` to release a burst.
Pass a positive count to `Emit(int count)` to override the default amount.
The Inspector controls lifetime in seconds, size, velocity, spread, gravity and color.
[Animation events](AnimationEvent.md) can also trigger a burst.

## Material

`Material Material { get; set; }`

`Material SharedMaterial { get; set; }`

Choose a [material](Material.md) in the Inspector or assign one from a script. Both
properties return `null` when the emitter uses its default color. Assign `null` to
restore that default.

Read `SharedMaterial` to inspect the current assignment without copying it. Editing
that material affects every mesh and emitter using it. Read `Material` to make a
private copy on first use and customize just this emitter. **Keep on Stop** can save
those edits to a separate material asset.

```csharp
var sparks = gameObject.GetComponent<ParticleEmitter>();
var fire = new Material(Shader.Find("Lightsteam/Unlit"));
fire.SetColor("emission", Color.Red);
sparks.SharedMaterial = fire;
sparks.Emit(12);
```

All three rendering pipelines accept custom surface and mesh shaders. The emitter
multiplies the material's `[BaseColor]` by the particle color in linear space. A
shader without that role supplies its own color and opacity. Render mode controls
blending and depth writes. Use the generated instanced pass to batch particles
and support soft intersections. A shader with only a forward pass draws each
particle separately. Decals, full-screen effects and texture generators cannot
be assigned as particle shaders in a game build.

## Rendering

The default `ParticleRenderMode.Solid` draws a small solid mesh per particle. Choose `AlphaBillboard` for translucent squares or `AdditiveBillboard` for bright sparks. Both billboard modes face each camera and use the shader's output alpha. They test against opaque depth and leave the depth buffer unchanged.

```csharp
var sparks = gameObject.GetComponent<ParticleEmitter>();
sparks.RenderMode = ParticleRenderMode.AdditiveBillboard;
sparks.SoftDistance = 0.12f;
sparks.SortingLayer = 1;
sparks.SortingOrder = 5;
sparks.Emit(32);
```

For Rasterized and Ray-tracing billboards, `SoftDistance` controls how far from opaque surfaces the particles start to fade. It accepts 0 to 10 metres. Zero disables fading. Without scene depth, particles retain their normal opacity.

Billboards sort individually alongside transparent meshes. For a cloud spanning a glass pane, give the cloud and glass the same [sorting layer and order](MeshRenderer.md#transparent-ordering). The camera draws particles behind the pane first, then the glass, then the nearer particles.
