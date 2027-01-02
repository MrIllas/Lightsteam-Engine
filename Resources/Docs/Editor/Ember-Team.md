# Ember sub-agents

Ember can divide a task among several workers and continue its own work while they run.
They share one project and one [Ember Chat](Ember-Chat.md) conversation. A developer's
changes can appear in the editor as soon as the editor accepts them.

## Try a team

Open **Panels > Ember Chat**. Give Ember a goal and say which parts can run together.
For example, try this in a test project.

```text
/delegate Add a coin counter. Have one developer write the pickup script
and another build the counter UI. Agree on the count property first.
Place two coins in the scene yourself. Have a reviewer check that each
coin increases the counter exactly once. Tell me what you verified.
```

By default, Ember decides when to delegate. Start a request with `/delegate` to ask for a
team explicitly or `/solo` to work with Ember alone. You can delegate from an ordinary chat.
The first assignment starts a managed task if you did not already have a checklist.

| Role | What it can do |
| --- | --- |
| Developer | Edit project files and scene objects, create assets, write scripts and run approved checks. |
| Animator | Author and review clips in the [Animation Editor](Animation.md), link animations and update Animator settings. Cannot start Play or edit scripts. |
| Researcher | Inspect authorized data, read code and consult the manual. Cannot edit or run tests. |
| Reviewer | Inspect work and request compilation or isolated gameplay checks. Cannot edit the project or load scripts into the editor. |

Ember gives each worker a name, such as **Spark**, and a specialty, such as UI developer.
Only Ember can create workers. It coordinates dependencies, reviews reports, integrates the
results and can return work to the same worker for revision. A finished assignment alone
does not establish that the combined game works. Check the [gameplay evidence](Ember-Tasks.md#gameplay-checks).

Ask Ember directly to open a different scene, move between windows or save a screenshot.
For artwork, Ember can assign a developer to generate an image. Review the prompt,
references and destination before approving. These assignments use the
[image provider](Ember-Providers.md#image-generation) and are unavailable in practice.

## Configure sub-agents

Open **Configuration > Ember > Sub-agents**. These settings apply across projects.

- **Maximum simultaneous sub-agents** starts at 3. Choose 0 to disable delegation or up
  to 16 workers in addition to Ember. Extra assignments queue. Your live work gets priority
  over [Evolve practice](Evolve-Ember.md#delegation-in-practice) for the next available slot.
- Turn off **Allow automatic delegation** to require an explicit request. You can also
  disable developer, animator, research or reviewer assignments individually. An explicit request
  cannot enable a disabled role.
- Each role starts with **Inherit Ember** and **Automatic** effort. To change it, select a
  saved **Profile** and **Effort** under the role. Check the provider, model and billing
  method. [Worker profiles](Ember-Providers.md#worker-profiles) can send project data to
  another provider and consume a separate allowance.
- **Show mini Embers** controls the small toolbar mascots. **Task-specific animations**
  controls the activity artwork for the lead and workers. Both start on. Hiding them does
  not stop work.

All workers share Ember's **Requests per run** limit. A worker can make several requests,
including corrections. Ember reserves a request for its own follow-up. At the run limit,
review the task and choose **Resume** to renew its request allowance. Provider limits and
charges still apply. See [Cost](Ember-Providers.md#cost).

## Follow and direct the team

Expand **Team** in Ember Chat. Queued assignments appear here before they start.
**Team notes** lists shared decisions and milestones when the team has published any.

In the toolbar below the menu, the large Ember stays on the right. Mini Embers appear to its left.
They stay in the same place while you play.
Each mascot switches independently among 34 activities, including typing code, checking a
build, playing, waiting for approval and celebrating. Brief actions can remain visible for
a moment. Hover for the current operation, model, time, requests and available usage data.
On a narrow toolbar, open **+N** to see the remaining workers.

1. Click a mini Ember or a row in **Team** to inspect the assignment, dependencies,
   messages, actions, results and report. **Show changes** lists the worker's recorded
   operations. Choose **Activity** to return to the transcript.
2. Choose **Message** or **Reply**, or start the draft with the worker's name, for
   example `@Spark Put the counter above the health bar.` Check the recipient before
   sending. Ember sees your direction. Send attachments and image requests to Ember.
3. Use `< Ember` to return to the main conversation. Right-click a mini Ember for
   quick access to worker controls.

**Pause** and **Resume** affect one worker. **Cancel** ends that assignment and keeps
changes already made. **Retry** is available for a failed or cancelled assignment while
the team is open. A finished worker leaves the toolbar after a brief celebration. Ember
can ask it for another revision until the worker or the task closes.

## Shared edits and approvals

Ember and the workers can think in parallel. The editor coordinates writes. A script has
one writer at a time. Two workers can edit separate components on the same object when
their assignments do not overlap. If two workers need the same script, ask Ember to
transfer it after the first edit. Your own edits take priority. After a conflict, have
the worker read the current state before trying again.

Your [window permissions and approval policies](Ember-Permissions.md) apply to the team.
When several actions need a decision, select a requester from the approvals list above the
composer. Review the action and its target. **Allow once** covers only that action.
**Allow for task** can cover matching requests from other workers on the same task.
Workers with independent work can continue while one waits. If you refuse a worker access
to a window, that assignment fails and Ember continues with the rest.

## Stop, recover or undo

Use **Stop** in the main conversation to pause the team. **Cancel task** ends everyone's
work and keeps changes already made. To reverse the team's recorded edits together, finish
or cancel the task and use [Undo in Ember Chat](History.md#ember-tasks).

After reopening a saved project, review the paused task and resume when ready. Ember
restores assignments and progress from its Vault and checks the current project again.
Temporary approvals expire. You may need to grant access again. If an image request was
interrupted, check the provider for a result or charge before resuming that worker
separately. Resubmitting can incur another charge. [Archives](Ember-Chat.md#archives)
and Markdown exports include team activity.

| If a worker is stuck | What to check |
| --- | --- |
| No team appears | Choose a model with tool calling, turn off **Text only** under **Skills**, and check the role switches and worker limit. |
| Queued | Look for a missing dependency or a busy worker slot. Ask Ember which milestone is needed. |
| Waiting for you | Open **Review approval** or reply to the worker's question. |
| Profile unavailable | Check the account, connection and model, then select the saved profile again. Ask Ember to reassign work if the destination changed. |
| Conflicting edit | Finish your edit. Ask Ember to inspect the result and coordinate the next writer. |
| Check could not run | Review **Auto-testing**, permissions and [gameplay checks](Ember-Tasks.md#gameplay-checks). Treat an unverified result as unresolved. |

## Team commands

Ember selects the `team` group through `discover_tools` and uses these commands inside
`engine_plan`. You can describe the work in ordinary language.

| Command | Use |
| --- | --- |
| `spawn_agent` | Ember assigns a `developer`, `researcher` or `reviewer` a task, optional criteria, dependencies and resources. The worker's name comes back immediately. |
| `team` | Inspect assignments, reports, resource ownership and shared notes. Supply a name for details. |
| `message_agent` | Send a message to another worker or Ember. Ember can request revisions from a finished worker. |
| `share` | Publish an interface or milestone. Set `ready` to true when dependent workers can proceed. |
| `handoff` | Ember transfers a resource using the exact key shown by `team`. |
| `wait_team` | Ember waits for an update when no independent work remains. It can name one worker. |
| `control_agent` | Ember pauses, resumes, retries, cancels or closes a worker. |

The `research` group's `investigate` command starts read-only assignments. Ember can
continue other work and collect the findings with `team` or `wait_team`.

[Ember](Ember.md) · [Ember tasks](Ember-Tasks.md) · [Ember Chat](Ember-Chat.md)
