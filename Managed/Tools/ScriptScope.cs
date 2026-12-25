using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Text;
using System.Text.Json.Nodes;

namespace Lightsteam.Tools;

// Moves scripts into a namespace, so copies that define the same classes can compile in one project.
static class ScriptScope
{
	// Returns the changed texts in the same order, and the old full names of their types.
	public static JsonNode Enclose(JsonArray files, string scope, CSharpParseOptions language)
	{
		var roots = files.Select(f => CSharpSyntaxTree.ParseText((string)f["text"] ?? "", language).GetCompilationUnitRoot()).ToArray();
		var namespaces = roots.SelectMany(root => root.DescendantNodes().OfType<BaseNamespaceDeclarationSyntax>()).Select(FullName).ToHashSet();
		var texts = new JsonArray();
		var types = new JsonArray();
		foreach (var root in roots)
		{
			texts.Add(Enclose(root, scope, namespaces));
			foreach (var type in root.DescendantNodes().OfType<BaseTypeDeclarationSyntax>())
			{
				types.Add(FullName(type));
			}
		}
		return new JsonObject { ["texts"] = texts, ["types"] = types };
	}

	// The name that reflection reports, such as "Game.Enemy+State".
	static string FullName(SyntaxNode node)
	{
		var name = node is BaseTypeDeclarationSyntax type ? type.Identifier.Text : ((BaseNamespaceDeclarationSyntax)node).Name.ToString();
		return node.Parent switch
		{
			BaseTypeDeclarationSyntax outer => FullName(outer) + "+" + name,
			BaseNamespaceDeclarationSyntax outer => FullName(outer) + "." + name,
			_ => name
		};
	}

	static string Enclose(CompilationUnitSyntax root, string scope, HashSet<string> namespaces)
	{
		var changes = new List<TextChange>();
		foreach (var directive in root.DescendantNodes().OfType<UsingDirectiveSyntax>())
		{
			if (directive.Name != null && namespaces.Contains(directive.Name.ToString()))
			{
				changes.Add(new TextChange(new TextSpan(directive.Name.SpanStart, 0), scope + "."));
			}
		}
		if (root.Members.FirstOrDefault() is FileScopedNamespaceDeclarationSyntax file)
		{
			changes.Add(new TextChange(new TextSpan(file.Name.SpanStart, 0), scope + "."));
		}
		else if (root.Members.Any())
		{
			changes.Add(new TextChange(new TextSpan(root.Members.First().SpanStart, 0), $"namespace {scope}\n{{\n"));
			changes.Add(new TextChange(new TextSpan(root.Members.Last().Span.End, 0), "\n}"));
		}
		return root.GetText().WithChanges(changes).ToString();
	}
}
