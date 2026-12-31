# Ember providers and cost

[Ember](Ember.md) uses the AI provider that you choose. This page covers the setup, models, context, prices and images.

## Profiles and providers

A profile stores a provider, its address, an authentication method and a model. You can have several. Open **View > Settings > Configuration > Ember > General**.

1. Turn on **Enable Ember**. This sends nothing.
2. Choose **Add profile**, give it a name and pick a provider.
   - For **OpenAI**, choose **ChatGPT plan** or **API key** under **Authentication**.
   - For **Anthropic**, choose **Claude Code** or **API key** under **Authentication**.
   - For **DeepSeek** or **OpenCode**, enter your API key.
   - **On your computer**: Ollama, LM Studio, llama.cpp or Unsloth Studio. Start the server first and check the suggested address. Enter only the scheme, host and port, for example `http://127.0.0.1:8888`.
3. Choose **Test connection** to load the list of models. This generates no text.
4. Pick a model or type its ID.
5. Choose **Save profile**. The first profile becomes active. **Active profile** switches between them.

API keys are stored in Windows Credential Manager, not in the project. Changing the provider or the address of a profile deletes its key. Ember never switches to another provider by itself. Use HTTPS when private data leaves your computer.

### Use a ChatGPT plan

1. Choose **OpenAI > Authentication > ChatGPT plan**. Select a saved account or choose **Add a ChatGPT account**.
2. Choose **Continue with ChatGPT**. In the browser, allow Lightsteam to use your plan. Return to the editor when prompted.
3. Pick a model from the list and choose **Save profile**. Select the profile under **Active profile**.

Eligible requests share your ChatGPT allowance and any credits you allow. **Manage usage** in the profile settings opens your ChatGPT limits. If you reach a limit, Ember stops. It never switches to a paid API key automatically. Switching authentication on an OpenAI profile keeps its saved key until you clear it or remove the profile.

Windows protects the session for your Windows user. **Sign out** ends access for all profiles using that account on this computer. Removing a profile keeps the account available. Sign in again with the same account to reconnect, or add a new account for a different workspace.

Plan requests always stream. They omit temperature and maximum output overrides. Ember records tokens without estimating an API charge. Image generation uses its own profile and may incur separate charges.

### Use Claude Code with your Claude plan

1. Choose **Anthropic > Authentication > Claude Code**. If needed, use **Install Claude Code** to open Anthropic's setup guide. Install the current native Windows client. Ember looks for Anthropic's signed `claude.exe` in your Windows profile's `.local\bin` folder and on PATH.
2. Choose **Sign in with Claude Code** and finish in the official client and your browser. If you already use a Claude plan in your terminal, choose **Test connection** instead.
3. Keep **default** to use your account's default model or choose another one. The list shows the version that your Claude Code runs for each model. The test checks the login without generating text. Your account determines which models you can use.
4. Choose **Save profile** and select it under **Active profile**.

If the list shows an older version than you expect, update Claude Code with `claude update` in a terminal and reopen the model list. Opus 5.6 and Sonnet 5.6 need Claude Code 2.1.354 or later.

All Claude Code profiles share your terminal login. To sign out, run `claude auth logout` in a terminal. Removing a profile keeps your login. Switching between **Claude Code** and **API key** on the same Anthropic profile preserves the saved key. Ember never switches to it automatically. If Claude Code reports API billing or you have an API key or gateway override in your environment, Ember stops. Check `claude auth status` and restart the editor after changing environment variables.

Requests count toward your Claude plan and may use enabled usage credits. Check **Manage usage** in the profile settings for limits. Ember records tokens without estimating an API charge. Plain text can stream. Editor actions appear after validation. Claude Code receives the context and attachments Ember sends. It runs without MCP or its own file and shell tools. Ember handles editor permissions, approvals and undo.

### Notes for some providers

- **Unsloth Studio**: load a chat model and leave out `/v1`. Enter a key from **Studio > Settings > API** unless keyless use is on.
- **OpenCode**: use a [Console API key](https://opencode.ai/docs/console/models/) and a paid chat model. The free models only work in the OpenCode client. Ember checks before each request whether your [Go plan](https://opencode.ai/docs/console/go) covers the model. If it does not, the request uses workspace credits. If the check fails, nothing is sent.

### Advanced

| Setting | Meaning |
| --- | --- |
| Override model input capabilities | Which file types the model accepts, if Ember detects them wrongly |
| Context window (tokens) | Size of the model's memory. 0 uses the size that the provider reports. |
| Maximum output tokens | Limits the length of a reply |
| Override temperature | Randomness, for models that support it |
| Stream responses | Shows text while it arrives |
| Timeout (seconds) | Longest time for a request, up to 3600. 0 waits until it finishes. |

## Worker profiles

Under **Configuration > Ember > Sub-agents**, choose a saved profile and reasoning effort
for developers, researchers and reviewers. **Inherit Ember** uses the active profile.
Each role starts with **Automatic** effort. Check the provider, model and billing method
before choosing another profile. A cloud worker can receive [project data](Ember-Permissions.md#data-sent-to-providers)
even when the lead uses a local model.

If you remove a selected profile or change its model or connection, select the profile
again to confirm the new destination. A worker cannot silently switch to another
profile. Image requests use [Image Generation](#image-generation). Practice workers use
the [model being tested](Evolve-Ember.md#delegation-in-practice).

## Reasoning effort

The lightning button in the chat sets how much the model thinks before it answers. More effort costs more tokens and time.

- **Automatic** is the default. Ember picks low effort for quick questions and routine edits, medium for scripts and debugging, and high or more for design and difficult tasks.
- **Provider default** sends no setting.
- The other levels depend on the model. **Off** disables reasoning where that is possible.

**Unsupported** means that the model has no levels. **Unknown** means that Ember could not find out. Open the model menu to refresh the list. Ember remembers your choice for each model.

## Context usage

A model can only read a limited amount of text at once, its context window. Click the indicator beside the composer to see what fills it: messages, results, tools, skills, project rules, manual excerpts and attachments. The sizes are estimates.

When the conversation gets long, Ember shortens older messages in its requests. The full text stays in the project. **Auto-compact at** sets when this starts. **Auto** uses 80% of the window. A lower value saves tokens and loses detail.

If the provider does not report a window size, Ember assumes 8,192 tokens. Enter the real size under **Advanced** to use all of it.

## Cost

Ember estimates the cost of cloud requests in US dollars. The indicator beside the composer shows the total. Click it for the cost of each turn. Local models show no price.

- A plus sign means that the real cost is higher, because part of it is unknown. This happens with stopped requests, models without a known price and generated images.
- Estimates use list prices, including lower prices for cached input. Taxes, discounts and credits are not included.

Prices come from the public [pi.dev](https://pi.dev) catalog, at most once a day per provider. The download sends no keys, messages or model choice.

## Account usage

**Configuration > Ember > Usage** shows the account of the active profile, where the provider offers this. **Manage** opens its website.

- **OpenCode Go** shows the used share and reset time of the five-hour, weekly and monthly limits.
- **DeepSeek** shows your balance.
- For **OpenAI**, **Anthropic** and **Ollama**, use the link to their website.

## Project usage

The same page shows the tokens and estimated cost of the open project, including retries, subagents, practice and images. The chart covers **7 days**, **30 days** or **Total**. The table lists every model. The numbers are saved in Ember's Vault and stay when you archive the conversation.

## Image generation

With **Automatic (Ember)**, Ember and image workers use the active profile and model. Ember checks the model catalog for image output, an image generation tool or a dedicated Images API. A model that can read images may still be unable to create them.

If the catalog omits capabilities, Ember marks support as unconfirmed. On a connection that can explicitly request an image, Ember tries once when you ask. Charges may apply even if the provider returns no image. Ember never switches profiles or retries with a different service. ChatGPT and Claude Code sign-in connections cannot generate images in Ember.

1. Under **Configuration > Ember > Image Generation**, leave **Automatic (Ember)** selected or choose a separate profile. A separate profile takes priority. For a compatible Images API, enter the image model ID. For ComfyUI, turn on **ComfyUI checkpoint workflow** and enter the checkpoint file name.
2. Set size, quality, count and transparency, and choose **Save image settings**.
3. In the chat, use **+ > Generate images** or ask for an image. Attached images serve as references. ComfyUI accepts one.

The result goes to [Ember's Vault](Ember-Chat.md#embers-vault). To confirm each request first, set **Send an image generation request** to **Always ask** under [Approvals](Ember-Permissions.md#action-approvals).

[Ember](Ember.md) · [Configuration](Configuration.md)
