# Ember and open-source game creation agents

**Keep Ember's C++ harness.** Use [Pi](https://github.com/earendil-works/pi/tree/main/packages/agent) as the closest open-source reference for its small agent loop, typed tools and checks before execution. [Pi leaves permissions to the host](https://github.com/earendil-works/pi#permissions--containerization). [OpenCode](https://opencode.ai/docs/permissions/) is the stronger reference for per-action permissions and [Codex](https://github.com/openai/codex/blob/main/codex-rs/app-server/README.md) for approvals across process boundaries.

| Open-source engine | What Lightsteam can borrow |
| --- | --- |
| [Solers, a Godot fork](https://github.com/brandlll-lee/SolersEngine#ai-native-engine-architecture) | The closest embedded agent. Check live scene state before edits and keep a record of what changed. |
| [GDevelop](https://wiki.gdevelop.io/gdevelop5/interface/ask-ai/) | Its [gameplay test runner](https://github.com/4ian/GDevelop/blob/master/newIDE/app/src/EditorFunctions/GameplayTestTools.js#L68-L105) distinguishes failed checks from tests that could not run. |
| [Estella](https://estellaengine.com/docs/agents/mcp/#tool-groups) | Load specialized tools on demand. Step Play, send input and read live components through editor commands. |
| [XEngine](https://github.com/FlameskyDexive/XEngine/blob/main/Tools/XEngine.Ai.Host/CapabilityCatalog.cs#L81-L106) | Label each tool with its risk, whether it needs a running editor and whether it can preview changes. |

The common pattern is to inspect the project, edit through engine APIs and use observed results to guide the next edit. Lightsteam already had approvals, task undo and [isolated Play](../Source/EmberBackground.cpp). Ember sent all command descriptions together and relied on the model to judge gameplay.

**[Gameplay checks](../Resources/Docs/Editor/Ember.md#gameplay-checks)** now compare expected and measured values. In the [physics test](../Source/EmberEditorTest.cpp), the crate settled at 0.495 m on frame 150, within the expected 0.48–0.52 m. Stale or unavailable measurements stay unverified.

**[Tool discovery](../Resources/Docs/Editor/Ember.md#tool-discovery)** lets the same model choose among [11 groups covering 77 commands](../Source/EmberActions.cpp). The opening catalogue measured 1,073 bytes versus 12,088 for the full plan definition. Each discovery round costs a model request, so smaller definitions do not guarantee lower total cost.

**[Self-optimization](../Resources/Docs/Editor/Ember.md#self-optimization)** follows [Meta-Harness](https://arxiv.org/abs/2603.28052). A model reads raw practice results and suggests one [harness](../Source/EmberHarness.h) change at a time. [Hidden editors](../Source/EmberTrialHost.h) measure it in disposable project copies, and [held-back requests](../Source/EmberPractice.h) confirm the winner before the user can apply it. After the last run, [the work of every run](../Source/EmberPracticeFiles.h) is added to the project for inspection. Permissions, approvals and safety rules are outside the harness format, so a suggestion cannot change them. Run `--ember-trial-test` from the build folder to check the whole path without a provider.

Source review against Lightsteam `7b6dffb`. Rankings reflect fit for editor-based game creation. No comparative benchmarks were run.
