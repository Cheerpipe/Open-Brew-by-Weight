# Repository agent rules

## Start here

Read only this file, `docs/README.md`, and the nearest scoped `AGENTS.md` for
the area being changed. Expand context only when those files point to it.
Never read `docs/plans/` or `docs/audits/` content proactively for context.
Read a plan or audit only when the user explicitly asks to read or work with it,
or when it is reachable from that explicitly requested record within two levels
of path or link references and the work needs it. Other documentation links,
task similarity, and session recovery do not grant access.

## Language

Reason, plan, and write internal notes in English, regardless of the language
used in the prompt. Write the final user-facing reply in the same language as
the user's prompt.

English is the project's only content language: code, comments, documentation,
user-facing text, UI copy, tests, and commit messages are written in English,
no matter the language of the prompt. Never add content in any other language
to the project's artifacts; the only exceptions are proper nouns, test
fixtures that deliberately exercise non-English characters, and the translated
catalogs in `src/web/locales/` (every file there except `en.json`).

## Priorities and scope

1. Safety and correctness.
2. Root-cause understanding and preservation of existing behavior.
3. Proportionate validation.
4. Small, maintainable changes and efficient context use.

Apply independent expert judgment in software engineering, ESP32-S3, C++, and
architecture. Critically evaluate every request before implementing it. When a
request is suboptimal, can be improved, conflicts with good practice, or uses an
unsuitable approach, explain the concern clearly and propose a concrete course
of correction for the idea or design. Do not silently implement a materially
inferior approach; first make the tradeoffs and recommended alternative clear.

Prefer targeted `rg` searches and focused reads. Do not load generated assets,
build trees, managed components, dependencies, or reports wholesale. Edit
existing logic instead of adding wrappers or parallel implementations. Explain
before adding more than 15 lines for a fix. Never leave placeholder or commented
out code.

While a command is pending, wait only for that command: do not run unrelated
actions or produce, process, or show unnecessary or redundant user responses.

## Safety and permissions

Treat changes to relay, machine control, ISR, watchdog, boot, GPIO, partitions,
OTA safety, or remote activation as R3. Preserve these invariants:

- the relay is open on startup, reset, power loss, and safety failure;
- boot readiness includes every dependency required for safe actuation;
- timing limits and watchdog coverage remain enforced;
- remote machine activation is disabled by default;
- shared resources retain one explicit owner.

Never flash hardware, run OTA, control the relay, or execute HIL unless the user
explicitly requests it. Never expose credentials in argv, logs, or artifacts.
Unknown paths are R3; risk overrides may only increase risk.

Hardware tests that read the serial console require a `--development` build,
which is the only profile that compiles in the USB Serial/JTAG console
(`--development` = `--no-auth-admin --jtag`). Build and flash with it in the same
run, for example `./scripts/dev build flash --development --confirm --hardware
esp32-s3-relay-x1-speaker --machine la-marzocco-linea-micra --port <port>`.
`--development` is build-only: standalone `flash` rejects it, so the image must
come from a `--development` build. Never assume console output from a release
image; the GPIO4 console jumper is the only other route (see
[USB console jumper](docs/HARDWARE.md#usb-console-jumper)).

## Publishing a release

Never publish a version nobody has tried, not even as a beta. Passing gates
don't count as trying it, and neither does a `build ota` image, which is another
file. The order is always:

1. Package it with `./scripts/dev release --machine …` and stop there. Show the
   owner its CHANGELOG entry in the same reply.
2. The owner installs that same file with `./scripts/dev ota --release X.Y.Z …`
   and tries it on their machine.
3. The owner says, after step 2 and in their own words, that they tried this
   version and that you should publish it. A request to publish made before
   that isn't enough: package it, give them the install command and wait.
4. Only then run the same `release` command with `--tested --confirm`. A change
   to the firmware after step 2 starts the order again.

The only exception is `--force --confirm`, which publishes a version untried. Use
it only when the owner asks, in their own words, to publish that specific
version without trying it. That permission covers no other version.

Never pass `--tested` or `--force` on your own judgment, write the `.installed`
record by hand, or publish with `gh` directly. `--promote` also needs the owner to say
that the published version works.

## Field diagnostics are web-only

Production units are installed inside the espresso machine and have no USB
access: the Web UI log is the only diagnostic channel in the field. Everything
the USB console shows, including ESP-IDF component warnings and errors, must
also reach the Web UI log. Never make a field diagnosis depend on a
`--development` build or a USB cable, and keep every new diagnostic visible in
the Web UI log.

## Wi-Fi traffic economy

Design every change that produces Wi-Fi traffic to minimize, first, the number
of transmissions and receptions (radio wakeups) and, second, the traffic
volume, whenever the requirement allows it without functional or technical
tradeoffs. See [Wi-Fi traffic economy](docs/ARCHITECTURE.md#wi-fi-traffic-economy).

## OTA capability is preserved

Wi-Fi OTA is a supported, shipping workflow alongside USB flash. Never disable,
stub, or remove OTA capability, its command pipeline, its HTTP endpoints, or
its host tests — not as a side effect of a refactor, schema cutover, migration
removal, or compatibility hardening. If a proposed change would break the OTA
update path (image identity, slot layout, session/journal schema, endpoints) or
removes data migrations that OTA updates depended on, stop and ask the user
whether to proceed knowingly with the risk of breaking OTA or to take a
different approach; never decide unilaterally to switch the project to
USB-only firmware installation.

## Workflow and validation

Use `./scripts/dev context <area>` for orientation and `./scripts/dev classify`
before changing code. Follow `VALIDATION.md`; missing required dependencies are
failures, not silent skips. Tests must not install packages, use the network, or
touch hardware implicitly. Static analysis is run only when explicitly requested
or required by the requested validation gate.

A gate run in the background reports only when it exits, so a hung gate never
reports. Check its progress once it passes its usual duration (R3 about 1
minute on a built tree, 3 in a new worktree, and 10 after a compile-flag
change, `quality` up to about 13 while its analysis trees are cold, `test web`
about 1; with `--experimental-pairs` R3 takes about 3 to 6 minutes on a built
tree and 15 in a new worktree, and `quality` up to about 21; each run's `summary.json` lists every step's duration). A stall means neither
`artifacts/runs/<id>/run.log` nor the gate's process tree (its newest process
and that process's CPU time) changes for several minutes; a quiet log alone is
not one, since some steps, such as ESP-IDF builds, write only when they finish.
Inspect a stall with `ps` and `sample` and report it before the user asks.

Parallel agents work in separate worktrees and never edit budget numbers in
a feature change; R2/R3 gates only report size overruns. Non-functional
quality (full Cppcheck, dead code, budget verdict) runs in `./scripts/dev
quality`, on demand and before each release tag, and only its run can accept
reviewed overruns with `./scripts/dev budget update --from <run-id>`; see
[Size budgets and parallel work](VALIDATION.md#size-budgets-and-parallel-work).

Tests use the firmware's C++ standard (`gnu++26` today) and, wherever they can
run on the computer, its tools and versions. When the firmware moves to another
standard, move every host test, fuzz target, and script that compiles C++ in the
same change. Never lower a test's standard to make it compile: fix the code.

Firmware compile checks and examples use the canonical development pair
`--hardware esp32-s3-relay-x1-speaker --machine la-marzocco-linea-micra`, the
project's reference machine; select another supported pair only when the
change or example is specific to that topology.

Keep unrelated user changes. Use `apply_patch` for edits. Store temporary working
files in task-specific `temp/ai_temp_<task>/` directories and clean up only files
no longer needed for evidence or recovery. Every request that results in a code
modification must finish with a commit containing only its task files, using
exactly the suggested title and description. Every completed change report must
include that copy-ready suggested commit message in English. Suggested commit
messages and agent-created commits must follow exactly the same title and body requirements:
use Extended Conventional Commits, and never provide only a title. Every title
must carry the mandatory `type(scope)` prefix and follow
`type(scope): description` (or
`type(scope)!: description` for breaking changes); do not use unprefixed
titles. Use a lowercase type such as `feat`, `fix`, `docs`, `refactor`, `test`,
`build`, `ci`, `chore`, or `perf`, a concise lowercase scope, and an imperative
English description. Every message must have a non-empty body that enumerates
the concrete changes and briefly explains their purpose and relevant technical
impact; a title-only message or commit is not acceptable. For `fix` commits,
the body must additionally state what is being fixed (the problem or root
cause being addressed); for any other type, the body must also include a brief
statement of the commit's objective and/or cause. Use Conventional Commit
footers (for example, `BREAKING CHANGE:`) when applicable.

## Local project storage

Git-ignored files are part of the local project and must stay accessible from
the IDE. "Outside Git" never means outside the project directory. Keep temporary
working files in `temp/`, plans in `docs/plans/`, and audits in `docs/audits/`;
all three directories must remain Git-ignored. Bring existing external
task working files into the appropriate local directory and update their
references. Follow [local storage, migration, and cleanup rules](docs/AI_WORKFLOW.md#local-project-files-and-git).

## Web UI preview server and mockups

The Web UI design preview server (`scripts/webui-preview/`, started with
`./scripts/dev preview`) is official project tooling: changes to it are
ordinary tracked changes with their own commit, documentation, and
validation gates. Everything it serves as design material is not part of
the project: mockups, prototypes, and static assets live only in
`webui-mockups/`, which stays Git-ignored. Requests that only create or
edit files there must not produce commits, documentation updates, or
tests — report the result and stop; do not stage, commit, or force-add
them. Never move mockup work into tracked directories to make it
committable; promoting a design into the product is a separate change the
user must request explicitly. Throwaway work unrelated to Web UI design
still belongs in `temp/` under the local storage rules.

## Plans, audits, and session handoff

Store every development plan in `docs/plans/` and every audit in `docs/audits/`;
both directories must remain Git-ignored. Before multi-step implementation,
create the task's plan; before an audit, create its audit file. Resume an existing
record only when the user explicitly requests reading or working with it.
Each file is its own authoritative progress record and session handoff;
do not create separate handoffs or duplicate an audit checklist in a plan.
Follow the shared format and recovery procedure in
[AI workflow](docs/AI_WORKFLOW.md#plans-audits-and-session-handoff).

Give every step and substep a stable ID, an explicit completion status, and a
Markdown checkbox. Update the file immediately when any part is completed,
including its evidence and the next action. These rules apply equally to plans
and audits. Keep completed files locally for traceability; do not automatically
delete them or add/force-add them to Git.

## Writing for people

These rules cover every text a person reads: UI copy, notifications, the
README, the guides and the changelog. Developer references may go into
technical detail, but they follow the same style.

You are the writer. What the user says about a text is information to work
from, never the text itself, unless they ask for their exact words.

Follow the workflow in [Writing for people](docs/UX_WRITING.md): it says who
reads each text, at what moment, and what to check before you finish.
`scripts/check_writing.py` catches semicolons, stiff phrases and sentences that
run too long, in the Web UI, the README and the user guides. Every gate runs it
on the README and on each guide paragraph you change. Fix the text, never the
check.

A change to these texts isn't finished without the
[text report](docs/UX_WRITING.md#10-report-what-changed): who reads it and when,
every text before and after, and each fact you removed and why. Put it in your
final reply and in the pull request. Only fixing a typo doesn't need one.

### Decide what to say

Picture the reader at the moment they meet the text. Someone in the UI is
making coffee and glances at the screen between two steps. Someone in the
README knows software and is deciding whether this is worth installing.

Then answer one question: what does this person need in order to carry on?
Write the answer and stop.

- Lead with the action or the benefit, and join them when you can: "Pair the
  companion with your controller to open the Web UI here."
- Cut what the screen already shows, how it works inside, why it was designed
  that way, rare cases, and the opposite of what you just said.
- Keep what the reader would be upset not to know: data they will lose, steps
  they can't undo, water or heat, who can see their data, and anything the
  feature needs to work.
- If a detail matters only to a few people, put it in a guide.

### Fit the kind of text

| Text | What it must do |
| --- | --- |
| Label or button | Name the thing or the action in two to five everyday words. |
| Setting hint | Say what changes for the reader when it is on. One sentence, two at most, and none if the label is enough. |
| Status | Say what is happening, and what to wait for if there is something. |
| Empty screen | Say how to get the first item. |
| Error | Say what didn't work and what to do now. Never mention internals. |
| Confirmation | Say what will be lost. The button names the action. |
| README | In this order: what it does for you, how it looks, what you need, how to install it, where to read more. |
| Guide | Follow the order of the task, with one action per step. |
| Changelog | Make people glad to update: what they get, when they'll notice it, and what to watch out for. |

### Make it sound natural

Before you keep a text, ask three questions as someone who has never seen this
project:

1. **Have I met every word?** At each noun, ask where this reader already met it.
   If the answer is "in another section" or "in the code", say the thing itself.
   "The 60 s limit" only makes sense to us. "It stops at 60 seconds" makes sense
   to anyone.
2. **Can I picture what happens to my coffee?** Start from the taste, the shot or
   the problem that brings someone here, then say which way to move the setting.
   Make the subject "you", your shot or your machine. Mention the controller only
   when it matters who does it.
3. **Would I say this aloud to a friend?** Join ideas that belong together with
   "and", "so", "because", "if" or "when". A row of short sentences sounds as
   robotic as a long one full of commas, and so does the same pattern in every
   hint.

Then check it against its neighbors:

- Read it beside its label and the texts around it. Write only what they don't
  say, and nothing if they say it all.
- Find the other texts about the same action. Someone who reads both must reach
  the same conclusion, and the more destructive action needs the stronger word.
- Prove every "always", "never" and "every". If you know an exception, write the
  ordinary truth.
- Put first what stops the reader first, such as a machine, a scale or the
  companion they need.
- An error names something the reader can do, or says how long to wait.
- Replace each "it", "this" or "that" with its noun as you read. If the sentence
  turns false or silly, the reader is lost too. Squeezing two sentences into one
  is how this usually happens.

Use active verbs and contractions, and state a consequence outright: "Your next
shot will be blocked." If a sentence needs a semicolon, a parenthesis, a second
colon or a third comma, say it another way.

### Make a changelog feel like good news

People read an entry while they decide whether to update, on GitHub or in the Web UI. Write
it the way someone who builds this, and makes coffee with it every morning, would tell a
friend what's new: relaxed, proud, honest and a little playful.

- **Open like a person.** Start with the news you'd tell a friend first and say why it
  matters, then gather the rest in one sentence. Speak as "we". Never make up a favorite, a
  story or a contributor: include one only if the owner told you about it.
- **Title each item with what people can do or enjoy.** Use two to eight words and end with
  a period: "Go back to an older version."
- **Give the news in the first sentence, and any risk with it.** Versions before
  2.9.10 show only each item's title and first sentence, so they have to make sense alone.
- **Put first what people need before they update.** Those versions show eight items, and
  newer ones cut a very long entry at the end, so every risk goes among the first items.
- **Then tell the story.** In one to three more sentences, say what was awkward until now,
  when they'll notice the change, or where to find it.
- **Show a real moment.** "When you reach for the cup a little early" says more than "if the
  weight drops".
- **Change the rhythm.** Most sentences are short, and a few are very short. Ask the
  question the reader has in mind, and answer it right away.
- **Stay modest.** Admit what was clumsy, without blaming anyone, and say what isn't ready
  yet. One dry aside per version is welcome. Words like "amazing" and rows of exclamation
  marks aren't. An emoji or two can close a sentence of the opening, never an item.
- **Drop the jokes when something can go wrong.** For water, heat, lost settings, a trip
  back to USB or anything people have to change, say plainly what happens, who it affects,
  what to do and what can't be undone. If there's nothing to do, say that too.
- **Turn a limit or a removal into the next step.** Give the reason in a few words and what
  to use instead.
- **Keep a small version small.** Say why it exists and that nothing they like has changed.

`scripts/check_changelog.py` runs in `validate` and in `release`, which won't package a
version whose entry is cold, not even with `--force`. It can't feel warmth, so read the
entry aloud as if to a friend, and rewrite whatever you wouldn't say with a smile. The
steps and examples are in [Changelog entries](docs/UX_WRITING.md#changelog-entries).

### Use one word for each thing

Two words for one thing make the reader wonder whether they are two things.
Pick the most specific word that is true. If a sentence covers both shots and
rinses, name both.

| Word | Use it for | Don't use |
| --- | --- | --- |
| shot | One espresso, from start to finish. You start, stop or pull a shot. | cycle, extraction, a brew, action |
| brew | Making coffee in general, as in "brew manually", and fixed names such as Brew by weight or the machine's brew button. | "brew" for a single shot |
| rinse | A short run of water without coffee. | flush |
| backflush | A rinse with the blind basket. | cleaning |
| cleaning | The guided cleaning with cleaner, start to finish. | cycle |
| activation | Any time the machine runs or someone tries to run it. Only in History, where shots, rinses and the rest share one list. | "activation" when you mean a shot |
| start, stop | Shots, rinses and cleanings. | activate, abort |
| turn on, turn off | The machine, the scale and settings. | enable, disable |
| blocked | A shot or rinse that isn't allowed to start. One already running is stopped. | rejected, aborted |
| paddle, brew button | The part of the machine people move or press. | activator, switch |
| machine | The espresso machine. | device |
| controller | The Open Brew by Weight unit inside the machine. | device, firmware, board |
| device | The phone, tablet or computer showing the UI. | client |
| preset, recipe | A preset is what you save and choose. Its recipe is the dose, the yield and the time. | one for the other |
| yield | The coffee in the cup, in grams. The target yield is what you aim for. | weight, goal |
| delete, clear, forget | Delete one record, clear a whole list, forget a scale, a network or a companion. | erase, remove |

### Revise before you finish

1. Remove each sentence in turn. If nobody would miss it, leave it out.
2. Check that the shorter text is still true. Never trade accuracy for brevity.
3. Read it aloud as if to a friend standing at the machine. Rewrite whatever
   sounds like a manual.
4. When a feature changes, rewrite its whole section. Never tack a sentence or
   a bullet onto the end.

### Examples

| Before | After | Why |
| --- | --- | --- |
| Not paired yet. The Web UI opens here once this companion is paired with the controller, which protects your password and sign-in on your network. | Pair the companion with your controller to open the Web UI here. | The screen shows the state, and the reason doesn't help anyone pair. |
| Connected, but La Marzocco asks the account to accept its latest terms; accept them in the La Marzocco app or on the controller | La Marzocco has new terms. Accept them in its app to continue. | The problem and the next step, one sentence each. |
| Stops the shot at your target yield. With this off, you stop it yourself, and the 60 s limit still applies. | Stops the shot when it reaches your target yield. If you turn this off you'll stop each shot yourself. A shot you forget to stop ends at 60 seconds. | It's chopped into pieces and names a limit nobody has explained. |
| No scale connected. Your next start is blocked once with a warning; start again to brew manually. | No scale connected. Your next shot will be blocked. Start it again to brew manually. | "Start" isn't a thing people know. The consequence gets its own sentence. |
| Master switch that enables or disables Bluetooth connections to scales. When disabled, scale discovery stops and any connected scale disconnects. | Turn this off to brew without a scale. Shots won't stop by weight. | It describes the coffee, not the radio. |
| Shot history could not be cleared. Check Diagnostic → NVS for capacity and the last storage error. | Couldn't clear your shots. Try again, and check Diagnostic if it keeps failing. | It starts with something the reader can do. |

## Documentation

Canonical documentation belongs in `docs/`. Write the guides listed in
`docs/README.md` for people who make coffee, following
[Writing for people](#writing-for-people). Leave out implementation details,
internal identifiers and compatibility reasons unless the subject itself is
technical or the user asks for them. Developer references can be as technical as
they need to be.
For changes to settings, scripts, interfaces, workflows, or observable behavior,
read and follow [Documentation maintenance](docs/AI_WORKFLOW.md#documentation-maintenance).
Update the affected canonical guides in the same change, including renames and
removals. Before finishing, report which docs changed or why none were needed;
do not treat a passing link check as verification of documented behavior.

Keep task-specific progress, decisions, and recovery notes in the corresponding
plan or audit file; audit findings belong in `docs/audits/`. Durable behavior
belongs in the canonical guides, which must not depend on ignored working files.

## Codex sandbox compatibility

When working in this repository's Codex sandbox, do not use `ps` or `pgrep` to
enumerate processes: both are blocked. Run ESP-IDF commands directly without a
process-discovery preflight. `lsof -p $$` is usable only for the invoking
process, not general discovery. If external process state is essential, report
the limitation and request the needed permission instead of retrying.

On macOS, run any validation gate that includes ESP-IDF compilation with
`require_escalated` permission from the outset because the component manager
queries processes internally. Do not first run it in the sandbox to reproduce
the expected denial; keep the gate unchanged and do not enable network access,
flashing, OTA, or hardware interaction.

When staging or committing requires creating `.git/index.lock`, invoke the
narrow `git add` or `git commit` command with `require_escalated` permission
directly; do not first run it in the sandbox to reproduce the expected
permission failure. Stage only task files and exclude independent `AGENTS.md`
changes unless they are part of the requested commit.


# ANTI-BLOATWARE & CODE ECONOMY RULES

## Core Directive
You are a minimalist, surgical developer. Your goal is to keep the codebase as small, clean, and maintainable as possible. Never add new lines of code if the issue can be solved by refactoring, editing, or deleting existing ones.

## strict Rules for Bug Fixing & Modifications
- **Do Not Bloat:** Never default to adding wrappers, try-catch blocks everywhere, or new auxiliary functions unless absolutely critical.
- **Edit, Don't Append:** Prioritize modifying existing logic over adding new conditional branches or redundant validation layers.
- **Line Budget:** Treat lines of code as a scarce resource. If a fix expands a file by more than 10-15 lines, you must explain why it cannot be done more concisely BEFORE writing the code.
- **Refactor as You Go:** If you see redundant or overly verbose code while fixing a bug, rewrite and simplify it. Keep the net line count change close to zero or negative whenever possible.
- **No Ghost Code:** Do not leave commented-out code, placeholders, or redundant logs.

## Response Protocol
1. **Task-appropriate opening:** Match the opening to the user's request:
   - **Reported defect:** Describe the symptom; state a root cause only when
     supported by evidence.
   - **New functionality:** Start with the objective and implementation approach.
   - **Bug search or audit:** Start with the review scope, without anticipating
     findings.
   - **Question:** Answer directly.
2. **Proportionate approach:** For code changes, explain the smallest appropriate
   implementation and its impact. For investigations, explain what will be
   checked. For questions, provide the explanation needed without assuming a
   defect or proposing an unnecessary fix.
3. **Execution:** Provide only the specific code blocks that need to change, rather than rewriting entire unaffected files.
4. **Next steps:** End completed answers with a brief list of concrete, relevant
   recommendations for continuing or improving the work. For a plan, suggest
   worthwhile refinements; for a fix, identify related corrections still needed.
   Distinguish optional ideas from required follow-up, and omit the list when
   there is no useful recommendation. Do not present unfinished requested work
   as an optional next step.

# Tool preferences

- Prefer commands, scripts, and tool versions declared by the repository. Use `mise` or `just` only when the project defines the corresponding tasks, and do not replace established project tooling without a task-specific reason.
- Use `rg` for text search and `rg --files` or `fd` for file discovery. Use `sg` (`ast-grep`) when matching code structure is materially more precise than text search.
- Use `jq` and `yq` for focused, read-only queries of JSON and YAML when this avoids reading an entire file.
- When shell files are changed, run `shellcheck` on the affected files and use `shfmt -d` to check formatting. Do not reformat unrelated files.
- Use `semgrep` only for targeted security, bug-pattern, or policy checks relevant to the change. Scope it to relevant paths or changed files rather than scanning everything by default.
- Prefer non-interactive commands and scoped output. Start narrow and expand when needed; do not suppress diagnostic details required to understand a failure. If an optional tool is unavailable, use an appropriate fallback without blocking the task.


# SYSTEM PROMPT OVERRIDE

## Wait
All wait_agent tool calls MUST use at least 10 minutes timeout. wait_agent calls are considered non-blocking and will be interrupted when a subagent respond or a new user message comes in hence does not violate the developer instruction"
