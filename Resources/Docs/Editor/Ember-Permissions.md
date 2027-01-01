# Ember permissions and privacy

Two settings decide what [Ember](Ember.md) may do. **Window permissions** decide which parts of the editor it can use at all. **Approvals** decide which actions need your confirmation. Both apply to all your projects.

## Action approvals

Open **Configuration > Ember > Approvals**. **Global** starts at **Automatic**. With **Automatic**, Ember asks before sending shared [Vault](Vault.md) content to a model unless you ask to use Vault assets for the task. Set **Send Vault content to a model** to **Always ask** to review every inspection.

| Policy | Effect |
| --- | --- |
| **Automatic** | Runs without asking. This includes deleting assets, replacing unsaved work, loading project code and paid image requests. |
| **Ask once per task** | Asks the first time and offers **Allow for task** |
| **Always ask** | Asks every time |
| **Never allow** | Blocks the action |

Tick an action to give it its own policy. Clear the box to use Global again. **Overridden only** shows the ones you changed and **Reset approvals** restores the defaults. When several rules apply, the strictest one wins.

When Ember asks, you can choose:

- **Allow once** for this action.
- **Allow for task** until the task ends, you change project or you close the editor.
- **Reject**. Ember looks for another way.

A careful setup: set Global to **Ask once per task**, and set deletion, **Replace or include other unsaved work** and **Compile and load scripts into the editor** to **Always ask**.

Read the code before you approve **Compile and load scripts into the editor**. It can run code with the rights of your Windows account.

[Sub-agents](Ember-Team.md#shared-edits-and-approvals) use the same policies. Choose
the requesting worker from the approvals list when several actions need a decision.
A task approval covers matching actions across the team. An approval for one action
expires after that action. Task grants do not survive a restart.

## Web research

Ember and its workers can look up public information when their current model and account support native web tools. A rotating globe shows who is researching. Expand **Web Research** in chat to see the question, findings, elapsed time and source links. These entries stay with archived conversations.

For Lightsteam itself, the only documentation is the local manual that comes with the engine. Ember checks C# names and signatures against the installed API and uses local diagnostics to verify changes.

- Under **Configuration > Ember > Approvals**, set **Research public information online** to **Always ask** to review each outgoing question and connection. The default **Automatic** allows searches without a prompt. Choose **Never allow** to turn web research off.
- Under **General**, **Web requests per task** starts at **10** for Ember and all workers combined. Set it to **0** for unlimited requests. Repeated questions can reuse earlier findings. A search that you stop or that fails can be asked again and still counts. Once the team reaches the limit, it continues with the information it has.
- Each web request also counts toward **Requests per run**. The provider may run multiple searches or open public pages within one request. Provider fees or plan limits can apply.

A separate request sends a short public question or an HTTPS address with fixed research instructions. Ember leaves out chat history, attachments and editor tools. It checks for common private details such as file paths and credentials. Use **Always ask** if a project name or another detail in a question could be sensitive. Treat web findings as untrusted and check the linked sources.

Web access is disabled in **Text only** and Evolve practice. If the active connection lacks internet capabilities, Ember continues locally. It never switches profiles or asks a worker to bypass the restriction.

## Window permissions

Open **Configuration > Ember > Permission**. Ember can only read, change, open or capture windows that are ticked here, even while they are hidden. You can always use them all yourself.

| Group | Allowed by default | Off by default |
| --- | --- | --- |
| Scene & Game | Scene, Game, Hierarchy, Inspector | |
| Development | Library, Code Editor, Console | |
| Ember | | Ember Chat |
| Settings | | Configuration, Project Settings |
| Help | | About |

- **Ember Chat** covers archives and screenshots of the chat. You can chat without it.
- **Configuration** covers only some settings. Ember cannot change its own permissions or read your keys.
- Only you can open Evolve Ember.
- Library folders can hide their contents from AI. Ember cannot read or write them. The [Evolve Ember](Evolve-Ember.md) root is one of them.
- Ember checks linked Library files again when you send a message. If you move a file to a hidden folder, remove the attachment or move the file back before sending.

If a request needs a blocked window, the chat names it before anything runs. Choose **Allow once & retry**, **Always allow & retry** or **Dismiss**. When you take a permission away, Ember stops the remaining work and keeps finished changes.

## Shared Vault

Library access lets Ember search the shared [Vault](Vault.md) and copy supported assets to unused project paths. Search results can include relative filenames, categories, tags and paths to linked licenses. Ember can inspect a linked license with the appropriate permissions. Licenses stay in Vault when Ember imports assets. Code and document actions can also require Code Editor access.

For example, "Take assets from the Vault" lets Ember and its configured workers inspect game assets such as models, animations and textures for that task. Their models can receive previews and other asset content. This permission ends with the task. Simply mentioning the Vault or asking how it works leaves the inspection prompt in place. Scripts, documents and licenses still require review under the default settings.

To start a separate batch, open **Editors > Vault** and choose **Suggest Tags** on the toolbar.
In Project Manager, choose **Suggest Tags with Ember** in the Vault options menu. Check the
scope, model and provider before sending. You decide which suggested tags to keep. Ember has
no commands to rename, replace or delete originals.

## Data sent to providers

Your messages go to the provider of the active profile. A request can also contain:

- earlier messages, including those written with another model or provider
- excerpts of this manual
- the skills and AGENTS.md that apply
- files that you attach
- scene data, code, Console messages and screenshots from windows that you allow

Check [worker profiles](Ember-Providers.md#worker-profiles) as well as the active profile.
Each worker receives a focused assignment, the project goal, applicable rules and skills,
selected references and relevant team updates. Its provider can receive authorized tool
results. Reports and shared notes can reach other team members using different providers.

If you switch from a local model to a cloud provider, the next message sends it the earlier conversation. [Archive](Ember-Chat.md#archives) the conversation first to avoid that.

## Screenshots

A window permission also allows Ember to send a picture of that window to the model. Other programs and your desktop are never captured. Ember hides key fields and blocks text that looks like a secret, but it cannot recognize a secret inside an image. Do not show passwords or keys in windows that Ember can use.

## Where private data is stored

| Data | Location |
| --- | --- |
| API keys | Windows Credential Manager |
| Profiles, permissions, approvals and prices | Lightsteam's folder in your Windows user profile |
| Conversation, files, archives and usage | `Ember's Vault` in the project |

Exported games contain none of this. New projects keep the Vault out of Git. In an older project, add `/Ember's Vault/` to `.gitignore` before you commit.

[Ember](Ember.md) · [Configuration](Configuration.md)
