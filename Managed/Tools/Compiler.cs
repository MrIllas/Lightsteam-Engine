using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Emit;
using Microsoft.CodeAnalysis.FindSymbols;
using Microsoft.CodeAnalysis.Formatting;
using Microsoft.CodeAnalysis.Host.Mef;
using Microsoft.CodeAnalysis.Rename;
using Microsoft.CodeAnalysis.Text;
using System.Reflection;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Lightsteam.Tools;

public static class Compiler
{
	static readonly Lazy<MetadataReference[]> references = new(() =>
		Directory.GetFiles(Path.GetDirectoryName(typeof(object).Assembly.Location)!, "*.dll")
			.Where(p => Path.GetFileName(p).StartsWith("System.") && !p.EndsWith(".Native.dll") ||
				Path.GetFileName(p) is "mscorlib.dll" or "netstandard.dll" or "Microsoft.CSharp.dll" or "Microsoft.VisualBasic.dll" or "Microsoft.VisualBasic.Core.dll")
			.Append(typeof(Behaviour).Assembly.Location).Select(p => MetadataReference.CreateFromFile(p)).ToArray());
	static readonly CSharpParseOptions language = new(LanguageVersion.CSharp14);
	static readonly CSharpCompilationOptions options = new(OutputKind.DynamicallyLinkedLibrary, allowUnsafe: true, deterministic: true);
	static readonly Lazy<MefHostServices> host = new(() => MefHostServices.Create(MefHostServices.DefaultAssemblies
		.Append(typeof(Microsoft.CodeAnalysis.CSharp.Formatting.CSharpFormattingOptions).Assembly).Distinct()));

	static JsonNode Node<T>(T value) => JsonSerializer.SerializeToNode(value);
	static string Text(JsonNode n, string key) => (string)n[key] ?? "";
	static JsonObject Span(Location location)
	{
		var s = location.GetLineSpan();
		return new JsonObject
		{
			["path"] = s.Path ?? "",
			["line"] = s.StartLinePosition.Line + 1,
			["column"] = s.StartLinePosition.Character + 1,
			["endLine"] = s.EndLinePosition.Line + 1,
			["endColumn"] = s.EndLinePosition.Character + 1
		};
	}
	static JsonObject Diagnostic(Diagnostic d)
	{
		var result = Span(d.Location);
		result["code"] = d.Id;
		result["severity"] = d.Severity.ToString();
		result["message"] = d.GetMessage();
		return result;
	}
	static JsonObject Shape(Type t)
	{
		var result = new JsonObject { ["type"] = Fields.Name(t), ["kind"] = Fields.Kind(t), ["name"] = t.Name };
		if (t.IsEnum)
			result["choices"] = Node(Enum.GetNames(t));
		if (Fields.Element(t) is Type e)
			result["element"] = Shape(e);
		if (Fields.Kind(t) == "vector")
		{
			var parts = Fields.Parts(t).ToArray();
			result["axes"] = Node(parts.Select(p => p.Name));
			result["integral"] = parts[0].PropertyType == typeof(int);
		}
		if (Fields.Kind(t) == "group")
			result["parts"] = new JsonObject(Fields.Parts(t).Select(p => KeyValuePair.Create<string, JsonNode>(p.Name, Shape(p.PropertyType))));
		if (Fields.Kind(t) == "curve")
			result["choices"] = Node(Enum.GetNames<WrapMode>());
		if (Fields.Kind(t) == "number")
		{
			result["integral"] = Type.GetTypeCode(t) <= TypeCode.UInt64;
			if ((bool)result["integral"])
			{
				result["min"] = JsonSerializer.SerializeToNode(t.GetField("MinValue").GetValue(null), t);
				result["max"] = JsonSerializer.SerializeToNode(t.GetField("MaxValue").GetValue(null), t);
			}
		}
		if (Fields.Kind(t) == "curve")
			result["initial"] = Fields.Encode(AnimationCurve.Linear(0, 0, 1, 1), t);
		else if (t.IsValueType || t == typeof(string))
		{
			result["initial"] = t == typeof(string) ? JsonValue.Create("") : Fields.Encode(Activator.CreateInstance(t), t);
		}
		else
			result["initial"] = null;
		return result;
	}
	static JsonObject Reflect(Assembly assembly, Dictionary<string, JsonNode> assets, CancellationToken stop)
	{
		var classes = new JsonObject();
		foreach (var t in assembly.GetTypes().Where(t => !t.IsAbstract && !t.ContainsGenericParameters && t.IsSubclassOf(typeof(Behaviour))))
		{
			stop.ThrowIfCancellationRequested();
			if (!assets.TryGetValue(t.FullName, out var file) || t.GetConstructor(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance, null, Type.EmptyTypes, null) == null)
				continue;
			var instance = Activator.CreateInstance(t, true);
			var fields = new JsonObject();
			foreach (var f in Fields.Of(t))
			{
				var field = Shape(f.FieldType);
				field["default"] = Fields.Encode(f.GetValue(instance), f.FieldType);
				field["header"] = f.GetCustomAttribute<HeaderAttribute>()?.Text ?? "";
				field["tooltip"] = f.GetCustomAttribute<TooltipAttribute>()?.Text ?? "";
				field["hidden"] = f.IsDefined(typeof(HideInInspectorAttribute));
				field["private"] = !f.IsPublic;
				if (f.GetCustomAttribute<RangeAttribute>() is { } range)
				{
					field["range"] = true;
					field["min"] = Math.Max(range.Min, field["min"]?.Deserialize<double>() ?? double.MinValue);
					field["max"] = Math.Min(range.Max, field["max"]?.Deserialize<double>() ?? double.MaxValue);
				}
				fields.Add(f.Name, field);
			}
			var bases = new List<string>();
			for (var b = t; b != null; b = b.BaseType)
			{
				bases.Add(b.FullName);
			}
			classes[t.FullName] = new JsonObject
			{
				["assetId"] = Text(file, "id"),
				["path"] = Text(file, "path"),
				["fields"] = fields,
				["bases"] = Node(bases),
				["uniqueBase"] = Session.UniqueBase(t)?.FullName,
				["sceneIcon"] = t.GetCustomAttribute<SceneIconAttribute>()?.Path ?? "",
				["gizmos"] = t.GetMethod(nameof(Behaviour.OnDrawGizmos), Type.EmptyTypes)?.DeclaringType != typeof(Behaviour) ||
					t.GetMethod(nameof(Behaviour.OnDrawGizmosSelected), Type.EmptyTypes)?.DeclaringType != typeof(Behaviour),
				["requires"] = Node(t.GetCustomAttributes<RequireComponentAttribute>().Select(a => a.Type.FullName))
			};
		}
		return classes;
	}

	static JsonNode Describe()
	{
		var types = new JsonObject();
		foreach (var type in typeof(Behaviour).Assembly.GetExportedTypes())
		{
			var members = type.GetMembers(BindingFlags.Public | BindingFlags.Instance | BindingFlags.Static)
				.Where(m => m.DeclaringType == type || m.DeclaringType == typeof(UI.Selectable))
				.Where(m => m is not MethodInfo method || !method.IsSpecialName)
				.Select(m => new
				{
					name = m.Name,
					signature = m.ToString(),
					kind = m.MemberType.ToString(),
					writable = m is FieldInfo { IsInitOnly: false, IsLiteral: false } || m is PropertyInfo { SetMethod.IsPublic: true },
					parameters = (m as MethodBase)?.GetParameters().Select(p => p.ToString()),
					usage = m.GetCustomAttribute<UsageAttribute>()?.Text
				});
			types[type.FullName] = Node(new
			{
				members,
				usage = type.GetCustomAttribute<UsageAttribute>()?.Text,
				values = type.IsEnum ? Enum.GetNames(type).ToDictionary(n => n, n => Convert.ToInt64(Enum.Parse(type, n))) : null
			});
		}
		return types;
	}

	static string MetadataName(INamedTypeSymbol t) => t.ContainingType == null ?
		t.ToDisplayString() : MetadataName(t.ContainingType) + "+" + t.MetadataName;
	static readonly Dictionary<string, CancellationTokenSource> jobs = new();
	public static JsonNode Run(JsonObject r)
	{
		var action = Text(r, "tool");
		if (action is "prepareCompile" or "cancelCompile")
		{
			var id = Text(r, "id");
			lock (jobs)
			{
				if (action == "prepareCompile") jobs.Add(id, new CancellationTokenSource());
				else if (jobs.TryGetValue(id, out var job)) job.Cancel();
			}
			return new JsonObject();
		}
		if (action == "api")
			return Describe();
		if (action == "template")
		{
			var name = Text(r, "name");
			if (!SyntaxFacts.IsValidIdentifier(name) || SyntaxFacts.GetKeywordKind(name) != SyntaxKind.None)
			{
				throw new ArgumentException("Use a valid C# identifier as the filename.");
			}
			return Node($"using Lightsteam;\n\npublic sealed class {name} : Behaviour\n{{\n    public float speed = 5f;\n\n    public override void WorldUpdate()\n    {{\n        if (Input.GetKey(Key.W))\n            transform.Translate(Vector3.Forward * speed * WorldTime.DeltaTime);\n    }}\n}}\n");
		}
		var files = r["files"].AsArray();
		if (action == "enclose")
			return ScriptScope.Enclose(files, Text(r, "scope"), language);
		if (action is not ("compile" or "analyze"))
			return Query(r, files).GetAwaiter().GetResult();
		var output = Text(r, "output");
		CancellationTokenSource source;
		lock (jobs) jobs.TryGetValue(output, out source);
		try
		{
			return Compile(r, files, action, source?.Token ?? default);
		}
		catch (OperationCanceledException) when (source?.IsCancellationRequested == true)
		{
			return new JsonObject { ["cancelled"] = true };
		}
		finally
		{
			if (source != null)
			{
				lock (jobs) jobs.Remove(output);
				source.Dispose();
			}
		}
	}

	static JsonNode Compile(JsonObject r, JsonArray files, string action, CancellationToken stop)
	{
		stop.ThrowIfCancellationRequested();
		var trees = files.Select(f => CSharpSyntaxTree.ParseText(Text(f, "text"), language, Text(f, "path"), Encoding.UTF8, stop)).ToArray();
		var compilation = CSharpCompilation.Create("GameScripts", trees, references.Value, options);
		using var dll = new MemoryStream();
		using var pdb = new MemoryStream();
		var emit = action == "compile" ? compilation.Emit(dll, pdb, options: new EmitOptions(debugInformationFormat: DebugInformationFormat.PortablePdb), cancellationToken: stop) : null;
		var errors = new JsonArray();
		foreach (var d in emit?.Diagnostics ?? compilation.GetDiagnostics(stop))
		{
			if (d.Severity >= DiagnosticSeverity.Warning)
				errors.Add(Diagnostic(d));
		}
		var result = new JsonObject { ["diagnostics"] = errors, ["ok"] = emit?.Success ?? !errors.Any(d => Text(d, "severity") == "Error") };
		if (emit?.Success != true)
			return result;
		var assets = new Dictionary<string, JsonNode>();
		for (int i = 0; i < trees.Length; i++)
		{
			var model = compilation.GetSemanticModel(trees[i]);
			foreach (var decl in trees[i].GetRoot(stop).DescendantNodes().OfType<ClassDeclarationSyntax>())
			{
				if (model.GetDeclaredSymbol(decl, stop) is INamedTypeSymbol type)
					assets.TryAdd(MetadataName(type), files[i]);
			}
		}
		var context = new GameContext();
		try
		{
			dll.Position = 0;
			result["classes"] = Reflect(context.LoadFromStream(dll), assets, stop);
		}
		finally { context.Unload(); }
		stop.ThrowIfCancellationRequested();
		var folder = Text(r, "output");
		Directory.CreateDirectory(folder);
		var bindings = result["classes"].AsObject().ToDictionary(item => item.Key, item => (string)item.Value["assetId"]);
		File.WriteAllText(Path.Combine(folder, "GameScripts.types.json"), JsonSerializer.Serialize(bindings));
		File.WriteAllBytes(Path.Combine(folder, "GameScripts.dll"), dll.ToArray());
		File.WriteAllBytes(Path.Combine(folder, "GameScripts.pdb"), pdb.ToArray());
		return result;
	}

	static readonly Lazy<AdhocWorkspace> workspace = new(() => new AdhocWorkspace(host.Value));
	static Project cachedProject;
	static readonly Dictionary<string, DocumentId> documentIds = new();

	static Project UpdateProject(JsonArray files, bool reset)
	{
		lock (documentIds)
		{
			if (cachedProject == null || reset)
			{
				documentIds.Clear();
				cachedProject = workspace.Value.CurrentSolution.AddProject("GameScripts", "GameScripts", LanguageNames.CSharp)
					.WithParseOptions(language).WithCompilationOptions(options).WithMetadataReferences(references.Value);
			}
			foreach (var f in files)
			{
				var name = Text(f, "path");
				if (f["text"] == null)
				{
					if (documentIds.Remove(name, out var oldId))
						cachedProject = cachedProject.RemoveDocument(oldId);
					continue;
				}
				var source = SourceText.From(Text(f, "text"), Encoding.UTF8);
				var document = documentIds.TryGetValue(name, out var id) ? cachedProject.GetDocument(id).WithText(source)
					: cachedProject.AddDocument(name, source, filePath: name);
				documentIds[name] = document.Id;
				cachedProject = document.Project;
			}
			return cachedProject;
		}
	}

	static async Task<JsonNode> Query(JsonObject r, JsonArray files)
	{
		var project = UpdateProject(files, (bool?)r["reset"] ?? true);
		var doc = project.Documents.Single(d => d.FilePath == Text(r, "path"));
		var action = Text(r, "tool");
		if (action == "format")
			return Node((await (await Formatter.FormatAsync(doc)).GetTextAsync()).ToString());
		var text = await doc.GetTextAsync();
		var line = text.Lines[(int)r["line"]];
		int pos = Math.Min(line.End, line.Start + (int)r["column"]);
		var model = await doc.GetSemanticModelAsync();
		var root = await doc.GetSyntaxRootAsync();
		int start = pos;
		while (start > 0 && SyntaxFacts.IsIdentifierPartCharacter(text[start - 1]))
		{
			--start;
		}
		if (action == "complete")
		{
			var prefix = text.ToString(TextSpan.FromBounds(start, pos));
			var prev = root.FindToken(Math.Max(0, start - 1));
			INamespaceOrTypeSymbol container = null;
			bool statics = false;
			if (prev.Parent is MemberAccessExpressionSyntax access && prev.IsKind(SyntaxKind.DotToken))
			{
				container = model.GetSymbolInfo(access.Expression).Symbol as INamespaceOrTypeSymbol;
				statics = container != null;
				container ??= model.GetTypeInfo(access.Expression).Type;
			}
			var items = model.LookupSymbols(pos, container, includeReducedExtensionMethods: true)
				.Where(s => s.CanBeReferencedByName && !s.IsImplicitlyDeclared && s.Name.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)
					&& (container == null || s.IsStatic == statics || s is INamespaceOrTypeSymbol))
				.OrderBy(s => s.Name).Take(150)
				.Select(s => new { name = s.Name, signature = s.ToDisplayString(SymbolDisplayFormat.MinimallyQualifiedFormat), replace = prefix.Length });
			return Node(items);
		}
		var symbol = await SymbolFinder.FindSymbolAtPositionAsync(doc, pos);
		if (action == "signature")
		{
			var node = root.FindToken(Math.Max(0, pos - 1)).Parent;
			var call = node.AncestorsAndSelf().OfType<InvocationExpressionSyntax>().FirstOrDefault();
			var signatures = call == null ? [] : model.GetMemberGroup(call.Expression).Select(s => s.ToDisplayString()).ToArray();
			return Node(signatures.Length == 0 ? symbol?.ToDisplayString() ?? "No symbol here" : string.Join("\n", signatures));
		}
		if (symbol == null)
			throw new InvalidOperationException("Place the caret on a symbol.");
		var solution = project.Solution;
		if (action == "rename")
		{
			var name = Text(r, "name");
			if (!SyntaxFacts.IsValidIdentifier(name) || !symbol.Locations.Any(l => l.IsInSource))
				throw new ArgumentException("Choose a project symbol and valid identifier.");
			var changed = await Renamer.RenameSymbolAsync(solution, symbol, new SymbolRenameOptions(), name);
			var edits = new JsonObject();
			foreach (var id in changed.GetChanges(solution).GetProjectChanges().SelectMany(c => c.GetChangedDocuments()))
			{
				var d = changed.GetDocument(id);
				edits[d.FilePath] = (await d.GetTextAsync()).ToString();
			}
			return edits;
		}
		var locations = new JsonArray();
		if (action == "definition")
		{
			foreach (var location in symbol.Locations.Where(l => l.IsInSource))
			{
				locations.Add(Span(location));
			}
			if (locations.Count == 0)
				locations.Add(new JsonObject { ["signature"] = symbol.ToDisplayString() });
		}
		else if (action == "references")
		{
			foreach (var group in await SymbolFinder.FindReferencesAsync(symbol, solution))
			{
				foreach (var l in group.Locations)
				{
					locations.Add(Span(l.Location));
				}
			}
		}
		return locations;
	}
}
