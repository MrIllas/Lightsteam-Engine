# Ember

Ember is the AI assistant inside the editor. It answers questions about Lightsteam, writes C# and shaders, and can work in your project: it creates objects, edits materials, compiles scripts, tests the game and builds it.

You bring the AI model. Ember connects to a cloud provider with your own key, or to a model on your computer. It starts turned off and sends nothing until you set it up.

## Quick start

1. Open **View > Settings > Configuration > Ember > General** and turn on **Enable Ember**.
2. Add a profile with your provider and model, and choose **Save profile**. See [Profiles and providers](Ember-Providers.md#profiles-and-providers).
3. Open **View > Ember > Ember Chat** and type a request.

To edit your project, Ember needs a model with tool calling. Other models can still answer questions.

Ember can [delegate work to sub-agents](Ember-Team.md) and continue its own work.
Developers can edit the open project. To keep a request with Ember alone, start it with
`/solo`. To turn delegation off across projects, set **Maximum simultaneous sub-agents**
to 0 under **Configuration > Ember > Sub-agents**.

## Things to ask

- “How do I make a camera follow the player?”
- “Place 100 boxes in a 10 by 10 grid with a one metre gap.”
- “Make a blue glass material for the selected mesh.”
- “Write a script that opens this door when the player comes near, and test it.”
- “Why does my build fail?”
- “Take a screenshot of the Scene window.”

Say what you want to see, name the objects and mention limits. Ember sees the selected object, so “this cube” works.

## Before you start

- **Ember can change your project without asking.** Every action starts at **Automatic**. To review actions first, change **Global** under [Action approvals](Ember-Permissions.md#action-approvals).
- **Undo works on whole tasks.** Use **Undo** and **Redo** at the top of the chat. See [History](History.md#ember-tasks).
- **Requests can cost money.** The chat shows an [estimate](Ember-Providers.md#cost). A task can make up to 100 requests before it stops and waits for you.
- **Your provider receives project data.** See [Data sent to providers](Ember-Permissions.md#data-sent-to-providers).

## All pages

| Page | Contents |
| --- | --- |
| [Ember Chat](Ember-Chat.md) | Messages, attachments, screenshots, Ember's Vault and archives |
| [Ember tasks](Ember-Tasks.md) | How Ember works in the editor, tests games and follows your rules |
| [Ember sub-agents](Ember-Team.md) | Delegate work, follow mini Embers and direct individual workers |
| [Ember providers and cost](Ember-Providers.md) | Profiles, models, reasoning effort, context, prices, usage and images |
| [Ember permissions and privacy](Ember-Permissions.md) | Approvals, window access and what is sent |
| [Evolve Ember](Evolve-Ember.md) | Let Ember practise to get better results from your model |

[Configuration](Configuration.md) · [Troubleshooting](../Troubleshooting/Diagnostics.md#ember-does-not-answer)
