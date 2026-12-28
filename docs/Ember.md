# Ember internals

How the AI assistant is built. To use it, read [Ember](../Resources/Docs/Editor/Ember.md) in the manual.

## Overview

```mermaid
graph LR
    Chat["Chat window"] --> Tasks["Task loop"]
    Tasks --> AI["ModuleAI<br/>request on a worker thread"]
    AI --> Provider["AI provider"]
    Provider -->|"text or proposed commands"| Tasks
    Tasks --> Checks["Permissions and approvals"]
    Checks --> Commands["Editor commands"]
    Commands -->|results| Tasks
    Commands --> Worker["Isolated worker<br/>compile and play"]
```

The model never touches the editor. It returns commands as data, and the editor decides whether to run them.

| Files | Role |
| --- | --- |
| `ModuleAI`, `EmberProtocol`, `EmberHttp` | Requests to the providers |
| `EmberChat`, `EmberComposer`, `EmberTranscript` | Chat window |
| `EmberTasks` | Checklists and the loop of request, command and result |
| `EmberActions` | List of commands, their arguments, permissions and approvals |
| `EmberEditor`, `EmberMaterials`, `EmberPhysics` | Run the commands |
| `EmberProcedure` | Loops and math for repeated edits |
| `EmberContext`, `EmberKnowledge` | Choose what goes into a request |
| `EmberApprovals`, `EmberWindows` | Policies and window permissions |
| `EmberVault`, `EmberHistory` | Files and conversations in the project |
| `EmberBackground`, `EmberPlayChecks` | Isolated compilation and gameplay checks |
| `EmberScreenshots`, `EmberCapture` | Pictures of windows |
| `EmberPricing`, `EmberUsage` | Prices and usage |
| `EmberHarness`, `ModuleEvolveEmber`, `WindowEvolveEmber`, `EvolveEmber`, `EmberPractice*`, `EmberTrial*` | Evolve Ember |

## Requests

`ModuleAI` works without the chat window. Use it on the engine thread:

```cpp
Ember::Job job = app->editor->ai->Generate(request);

// In a later frame
partial += job->TakeText();
if (job->Done())
{
	const auto& result = job->GetResult();
	if (!result.error.empty())
	{
		LOG(LOG_TYPE::ERRO, "%s", result.error.c_str());
	}
}
```

A job copies the active profile and runs on a worker thread. `Cancel()` stops it. `Test` checks a connection and `Discover` lists the models. Workers never receive pointers to the scene or the interface.

## From proposal to change

1. The model first gets a short list of command groups and picks the ones it needs. This keeps requests small.
2. It proposes a plan with one or more commands.
3. The editor checks the whole plan: arguments, window permissions and policies. If a step is invalid, nothing runs and the model gets the error.
4. The commands run on the engine thread, one step per frame. Each step checks the permissions again.
5. The results go back to the model, until it finishes the task or asks a question.

A finished checklist item must name a successful result as evidence. For gameplay, a failed check only counts as fixed when the same check passes later.

Every change of a task is recorded in the project history, so the user can undo the task as a whole.

## Isolated worker

Compiling and testing scripts runs project code. Ember does this in a separate process (`--ember-worker`) inside a Windows AppContainer without network access or access to user files. If the container cannot be created, the check fails. It never runs without it.

The worker gets the current scripts and scene and returns messages, transforms and measured values. It has no renderer. The editor draws pictures of the result itself. If the scene or scripts changed in the meantime, the result is discarded.

## Files

| File | Location | Contents |
| --- | --- | --- |
| `ember.json`, `skills.json` | User folder of Lightsteam | Profiles without keys, permissions, approvals, skills |
| `ember-harness.json` | User folder of Lightsteam | Applied improvements |
| `ember-prices.json` | User folder of Lightsteam | Prices of the models |
| API keys | Windows Credential Manager | |
| `session.json`, `usage.json` | `Ember's Vault` in the project | Conversation, files and usage |

## Evolve Ember

A *harness* is everything that shapes a request without being the model: guides, rules, advice for errors, the first command groups and the size of results. Permissions, approvals and safety rules are not part of `Ember::Harness`, so Evolve Ember cannot change them.

1. `ModuleEvolveEmber` is an editor-only module. It adds the `Evolve Ember` Library root and owns the Evolve Ember window and [Evolve Ember](../Resources/Docs/Editor/Evolve-Ember.md) pipeline.
2. `Ember::EvolveEmber` runs each request with the current harness.
3. Each run starts a hidden editor (`--ember-trial`) on a temporary copy of the project. `trial.json` describes the run and `result.json` receives the outcome.
4. `EmberPracticeFiles` adds the work of each run to the `Evolve Ember` root when it ends. Practice copies omit that root, so no run sees the work of another. The root allows user read and write, and no AI read or write. AI listings hide it and AI path checks reject it.
5. The judge scores AI performance, engine support and result quality separately. Only quality enters the ranking. The suggestion model receives practice findings and proposes one change.
6. The best change must hold up on requests that were kept back. Only the final reviewer sees comparisons across both groups.
7. `EmberPracticeLog` renders patch notes for Evolve Ember and the Markdown files. The final review is advisory. Stops and failed reviews keep a local summary.

The method follows [Meta-Harness](https://arxiv.org/abs/2603.28052). The [local test runner](Testing.md) exercises the workflow without a provider using `--ember-trial-test`.

## Adding a command

1. Add an entry to the command list in `EmberActions.cpp` with its group, arguments, permissions and approval.
2. Implement it in `EmberEditor.cpp` or a file for its area. Use the [authoring services](Scripting.md#authoring-services) or scene functions that the windows use.
3. Return a short result that lets the model check what happened. Never include keys or private paths.
4. Make it reversible through the project history, or give it an approval rule.
5. If available, extend `Tests/Source/EmberEditorTest.cpp` and run `--ember-test` with the local runner.

## Why a custom agent

Ember is written in C++ instead of using an existing agent framework. It needs live access to the scene, one step per frame, and undo for every change. These projects influenced it:

- [Pi](https://github.com/earendil-works/pi/tree/main/packages/agent): a small loop with typed tools.
- [OpenCode](https://opencode.ai/docs/permissions/): permissions for each action.
- [GDevelop](https://wiki.gdevelop.io/gdevelop5/interface/ask-ai/): separate results for failed checks and checks that could not run.
- [Estella](https://estellaengine.com/docs/agents/mcp/#tool-groups): groups of tools that load on demand.

[Architecture](Architecture.md) · [Testing](Testing.md)
