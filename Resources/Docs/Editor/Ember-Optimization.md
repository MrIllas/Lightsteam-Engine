# Ember Optimization

**View > Ember > Ember Optimization** lets [Ember](Ember.md) practise requests and look for changes to its own instructions and settings that give better results with your model. The AI model itself does not change. Ember never practises or applies a change on its own.

**Practice can use millions of tokens.** Set a limit before you start.

## Run a practice

1. Choose the **Model to improve** and the **Model that suggests changes and scores results**. Set the **Effort** of each. This does not affect the chat.
2. Choose requests: messages from your chats, your own text or the bundled Lightsteam tasks.
3. Set **Tries per request**, **Changes to try**, the token limit and, for paid providers, a cost limit. The window shows an estimate.
4. Choose **Start practice**. You can keep working and close the window. **Stop** keeps the results so far.
5. Review the results and choose **Apply** if you like the change. **Remove improvements** goes back to the original.

A change applies to one model, in every project. It can affect Ember's guides, rules, advice for errors, final review, first choice of tools, project overview and the size of results. Your permissions, approvals and the safety rules cannot be changed this way.

If the project has an `AGENTS.md`, review it in [Project Settings](Project-Settings.md#ember) before you start. Closing the editor ends the practice for good.

## How practice works

A hidden editor runs each request in a temporary copy of your saved project. Your open project is only read. The copy leaves out Ember's Vault and earlier practice results.

- Actions in the copy run without asking, within your window permissions. Actions set to **Never allow** stay blocked. Importing outside files, exporting games and generating images are always blocked.
- A chat message starts from the scene as it was then, if Ember saved it. Other files are as they are today. Requests that no longer fit are skipped. Messages with attachments cannot be repeated.
- A third of the requests, at least one, is held back for a final test. The model that suggests changes never sees them.
- A change wins if its score is at least 5 points higher, or equal with 20% fewer tokens. **Apply** also requires that it is not worse on the held-back requests.

With a single request nothing can be held back, so no test shows whether the change helps elsewhere.

## Scores

Scores go from 0 to 100, with a reason.

- **Automatic checks** measure the result. Only the bundled tasks have them.
- **AI evaluator** is the opinion of the model you chose. It does not know which version made the result. A run with a recorded problem, such as a failed compile, gets 40 at most.

The ranking uses the average of both, or only the AI's score when there are no checks. Open a request to see its runs and change a score you disagree with. Your score replaces both. If this makes another change the best one, choose **Test on held-back requests** before you apply it.

**Low confidence** appears with fewer than 12 requests or fewer than 3 of your own. The bundled tasks alone say little about your project.

## Inspect and play the results

When a run ends, Ember adds what it made to `Assets/Ember Practice`. You do not have to wait for the rest of the practice. During Play, the files appear in the Library after you stop. There is one folder per practice, request and run:

```text
Assets/Ember Practice/2026-12-24 21.30.05/Rising platform/Current run 1
Assets/Ember Practice/2026-12-24 21.30.05/Rising platform/Suggestion 2 run 1
```

Open the scene of a run from the [Library](Library.md) to look at it and play it.

- The files are copies with their own IDs. Your assets do not change, and **Undo** does not remove the copies.
- Scripts get their own namespace. Scripts that do not compile are saved as `.cs.txt`, so that your project still compiles.
- Runs that changed nothing or did not finish have no folder.
- Delete the folder when you no longer need it. **Exported games include its scripts.**

## Logs

Each run has a log beside its folder, such as `Current run 1 log.md`. It is saved as soon as the run ends. Choose **Log** under a run to read it. It has the request, time, tokens, scores, problems, every action and the answer. Text that may contain a password or key is left out.

## Cost and privacy

- Practice counts in [project usage](Ember-Providers.md#project-usage). Ember keeps part of the limit for the final test. Two runs at once can go slightly over it.
- The cost limit needs a model with known prices. Otherwise only the token limit applies.
- Chat messages, results and project files go to the providers of both models. Ember warns you when a chat used a different one.

[Ember](Ember.md) · [Ember permissions and privacy](Ember-Permissions.md)
