# Contributing

Read [Building the engine](docs/Building.md) to set up your computer and [Architecture](docs/Architecture.md) to find your way around the code.

## Making a change

1. Create a branch from `main`.
2. Keep the change focused on one thing.
3. Build **Debug** and **Release** for x64 without new warnings.
4. Run the [checks](docs/Testing.md) for the part you changed.
5. Update the documentation and the *Unreleased* section of the [changelog](CHANGELOG.md).
6. Open a pull request that says what changed, why, and how you tested it.

## C++ style

- Indent with tabs. Put braces on their own line and spaces around operators.
- Use PascalCase for classes and functions, and camelCase for variables and parameters.
- Write clear control flow. Avoid compressed statements.
- Put declarations in headers and implementations in source files.
- Give each class and function one responsibility.

```cpp
bool ModuleExample::Start()
{
	for (int i = 0; i < count; i++)
	{
		if (!items[i]->Load())
		{
			return false;
		}
	}
	return true;
}
```

## Design rules

- Use the existing structure of Application, modules, components, resources and windows before you add a new abstraction.
- Give every system with state a clear owner and a clear lifetime.
- **Keep editor code out of the player.** Code in `LightsteamCore` must work without the editor.
- **Never edit third-party code** in `Source/External`. Put additions in `<LibraryName>Utilities.h/.cpp`, such as `JoltUtilities` or `ImGuiVulkanUtilities`. Record a library update in the [dependency notes](Source/External/X64-DEPENDENCIES.md).
- Call the renderer, the scene and the editor services on the engine thread only.
- Keep saved numbers stable. Component and resource type numbers are stored in project files.

## Documentation

| Change | Update |
| --- | --- |
| Something users see or do | The manual in `Resources/Docs` |
| The C# API | The page of the type in `Resources/Docs/API` |
| How the engine works inside | `docs` |

The editor reads the manual, so its pages follow a few rules:

- Each page has one level-one heading, which is its title. A folder is a category.
- Pages in `Editor` have the exact name of their window. Pages in `API` have the name of their type, and each member has its own heading. F1 depends on this.
- Links are relative and stay inside `Resources/Docs`. Check links to a heading when you rename it.
- `Source/WindowDocs.cpp` links to some pages by path. Update it when you move a page.

People find pages by searching. A result must contain every word they typed in one section, and the search knows no synonyms. Use the everyday word beside the technical one, for example “magenta or pink”, and make headings say what the reader wants to do.

Use short sentences and address the reader as “you”. Compile the code samples.

## Reporting problems

Open an [issue](https://github.com/MrIllas/Lightsteam-Engine/issues) with the engine version from **Help > About**, your Windows version and graphics card, the steps and the first error in the Console. Remove private paths and keys.
