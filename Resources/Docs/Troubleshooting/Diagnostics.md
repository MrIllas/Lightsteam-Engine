# Troubleshooting

Capture the first relevant error in the [Console](../Editor/Console.md) and note whether it occurred while editing, entering Play or building. Turn on the Console's **Engine** button first, since engine messages start hidden. Repeating an operation can hide the original error among later messages.

## Game view is empty

Check the main camera in Configuration, its active state and clip planes. Verify the object's transform and mesh, assign a material and verify shader compilation. The Scene camera can see objects outside the Game camera's view.

## Input is unresponsive

Click inside Game during Play. Use `GetKey` for continuous input and `GetKeyDown` for a single press. Confirm that the object and script are enabled. A paused game needs a Tick or Resume.

## A script is missing or stale

Save all documents and check **Code Editor > Problems**. The first compilation error can prevent all new types from loading. Restore missing script metadata or reassign the attachment in Inspector. A paused session retains its existing assembly. Restart Play after compiling.

## A build fails

Save affected scenes and shader files. Finish editing material values before building. Check each enabled scene for a camera and unresolved script fields. Include assets accessed by computed UUID. For a working editor scene that fails after distribution, compare the complete [export folder](../Building/Export.md) with the copied files.

## Ember cannot complete a request

Check the active model, endpoint and provider credentials in Configuration. A planning model needs function calling for editor actions. Inspect the missing window permissions and the request limit before retrying. Never paste an API key into chat or a bug report.

[Ember](../Editor/Ember.md) · [Configuration](../Editor/Configuration.md)
