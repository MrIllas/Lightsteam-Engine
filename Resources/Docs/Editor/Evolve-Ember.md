# Evolve Ember

**View > Ember > Evolve Ember** lets [Ember](Ember.md) practise requests and look for changes to its own instructions and settings that give better results with your model. The AI model itself does not change. Ember never practises or applies a change on its own.

**Practice can use millions of tokens.** Set a limit before you start.

## Run a practice

1. Choose the **Model to improve** and the **Model that suggests changes and scores results**. Set the **Effort** of each. This does not affect the chat.
2. Choose requests: messages from your chats, your own text or the bundled Lightsteam tasks.
3. Set **Tries per request**, **Changes to try**, the token limit and, for API keys, the **API cost limit**. The window shows an estimate.
4. Choose **Start practice**. You can keep working and close the window. **Stop** keeps the results so far.
5. Read **Final Evaluation**, then review the results and choose **Apply** if you like the change. **Remove improvements** goes back to the original.

A change applies to one model, in every project. It can affect Ember's guides, rules, advice for errors, final review, first choice of tools, project overview and the size of results. Your permissions, approvals and the safety rules cannot be changed this way.

If the project has an `AGENTS.md`, review it in [Project Settings](Project-Settings.md#ember) before you start. Closing the editor ends the practice for good.

## Delegation in practice

**Allow delegation during practice** starts on. Turn it off before starting a practice
to measure the lead alone. Practice workers use the **Model to improve** and its selected
effort, even when [live workers](Ember-Team.md) have separate profiles. The scoring model
stays independent.

Practice and live work share the **Maximum simultaneous sub-agents** setting. Live work
has priority for the next available slot. A limit of 0 disables delegation. The same
delegation settings apply across the baseline and every candidate. If you change worker
limits or roles during a delegated practice, start a new practice.

Each practice worker uses the temporary project and the practice permissions. Its usage
counts toward the practice budget. The log names the worker beside its actions.

## Use ChatGPT or Claude Code

Sign in and save a [ChatGPT plan](Ember-Providers.md#use-a-chatgpt-plan) or [Claude Code](Ember-Providers.md#use-claude-code-with-your-claude-plan) profile. You can use either one for both roles or choose a different profile for each. For example, Claude Code can practise while ChatGPT scores the runs, suggests changes and writes the final evaluation.

**Start practice** authorizes background requests using the selected profiles. Ember checks subscription sign-in before sending practice requests. A change to a selected model or connection stops practice. Start a new practice to use the new settings. Claude Code uses the account signed in on this PC.

The token limit covers both roles. Subscription requests count against your plan and can use enabled credits. Ember never switches to a saved API key when a plan runs out. If you also select an API key profile, the dollar limit applies only to API requests with known prices.

## How practice works

A hidden editor runs each request in a temporary copy of your saved project. Your open project is only read. The copy leaves out Ember's Vault and earlier practice results.

- Actions in the copy run without asking, within your window permissions. Actions set to **Never allow** stay blocked. Importing outside files, exporting games and generating images are always blocked.
- A chat message starts from the scene as it was then, if Ember saved it. Other files are as they are today. Requests that no longer fit are skipped. Messages with attachments cannot be repeated.
- A third of the requests, at least one, is held back for a final test. The model that suggests changes never sees them.
- A change wins if its score is at least 5 points higher, or equal with 20% fewer tokens. **Apply** also requires that it is not worse on the held-back requests.

With a single request nothing can be held back, so no test shows whether the change helps elsewhere.

## Scores

Open a request in **Results** to see patch notes for each try. Scores range from 0 to 100. An evaluation can show N/A when there is too little evidence. N/A scores stay out of averages.

| Score | What it measures |
| --- | --- |
| AI performance | How well Ember chose tools, handled limits, verified its work and described the result |
| Engine capabilities | How well Lightsteam supported this request. A conversation may need no engine features |
| Result quality | How much of the request the user received. This decides the ranking |

For bundled tasks, result quality averages the evaluator's quality score and the percentage of automatic checks passed. For other tasks the evaluator supplies the quality score. A recorded failure such as a script that still fails to compile caps calculated quality at 40. AI and engine performance depend on the cause of the problem.

The evaluator sees editor actions, recorded changes, checks, the tool list and access restrictions. It judges each try without knowing which configuration ran it. It reports AI, engine, shared and undetermined issues separately, along with deliberate practice restrictions. Check its evidence against the log. It has no screenshot of the result.

## Final evaluation

After practice and any held-back tests, the scoring model reviews the results together. **Open Final Evaluation** opens `Final Evaluation.md` in the session folder. The same Markdown appears in the Evolve Ember window. Look for regressions, recurring issues and separate recommendations for Ember and engine development. The AI verdict is advisory. **Apply** still uses measured comparisons and requires your choice.

A try's change column compares the same request and try number with Current. Session averages give each comparable request equal weight after averaging its scored tries. The tables separate practice from held-back tests. A dash means no comparison is available.

After practice, edit any of the three scores or choose **Reset** next to one. A manual score replaces the calculated value for that category. This updates the reports and marks the AI verdict outdated. **Regenerate Final Evaluation** requests another review within the remaining budget. If a different configuration wins, choose **Test on held-back requests** before applying it. Completing a new test refreshes the review automatically when budget allows.

**Low confidence** appears with fewer than 12 requests or fewer than 3 of your own. The bundled tasks alone say little about your project.

## Inspect and play the results

When a run ends, Ember adds what it made to the `Evolve Ember` root in the [Library](Library.md). You do not have to wait for the rest of the practice. During Play, the files appear in the Library after you stop. There is one folder per practice, request and run:

```text
Evolve Ember/2026-12-24 21.30.05/Rising platform/Current run 1
Evolve Ember/2026-12-24 21.30.05/Rising platform/Suggestion 2 run 1
```

Open the scene of a run from the [Library](Library.md) to look at it and play it.

- You can read and change the `Evolve Ember` root. Ember's chats and editor commands cannot read or write it.
- The files are copies with their own IDs. Your assets do not change, and **Undo** does not remove the copies.
- Scripts get their own namespace. Scripts that do not compile are saved as `.cs.txt`, so that your project still compiles.
- Runs that changed nothing or did not finish have no folder.
- Delete folders inside it when you no longer need them. **Exported games include their scripts.**

## Logs

Each run has a log beside its folder, such as `Current run 1 log.md`. It is saved as soon as the run ends. Choose **Log** under a run to read it. It starts with the evaluation and keeps the request, time, tokens, scores, problems, every action and the answer. Text that may contain a password or key is left out.

## Cost and privacy

- Practice counts in [project usage](Ember-Providers.md#project-usage). Ember reserves part of the limit for the final test and review. If the review fails, the budget runs out or you choose **Stop**, Ember saves an incomplete local summary. Stop cancels pending requests. Two runs at once can go slightly over it.
- Chat messages, results and project files go to the providers of both models. Ember warns you when a chat used a different one.

[Ember](Ember.md) · [Ember permissions and privacy](Ember-Permissions.md)
