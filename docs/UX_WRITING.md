# Writing for the people who use it

This guide says who reads our texts, what they are doing at that moment, and
how a text gets made. Follow it for anything a person reads: the Web UI, the
companion's page, notifications, the README files, the user guides and the
[changelog](#changelog-entries).

The style rules and the word list are in **Writing for people** in
[AGENTS.md](../AGENTS.md). They help you write a sentence well. This guide
helps you decide whether the sentence should exist, and what it has to do.

## Who we write for

These profiles are assumptions. They come from the project's goals and from
questions people asked in public issues, not from interviews. One person can
fit several of them.

| Profile | Knows | May not know | Wants |
| --- | --- | --- | --- |
| **Everyday brewer** | How to make coffee on this machine | That there is a Web UI, or how it works | Coffee, with nothing new to learn |
| **Coffee geek** | Dose, yield, ratio, flow, channeling | Firmware, networks, and our own terms | A better shot, and to know why the last one was off |
| **Builder** | How to follow a careful guide | Electronics or firmware, for a first project | To finish the build and trust that it's right |
| **Home integrator** | Home Assistant, servers, networks | Our own terms | To connect it once and have it keep working |

Our default reader is the **coffee geek**. Use coffee words freely and explain
everything else. When a text can reach the everyday brewer, such as a sound, a
blocked shot or a notification, it must make sense without the Web UI.

## What they are doing

The same person needs different texts at different times. The moment decides how
much to say, more than the profile does.

| Moment | Where | State of mind | What the text owes them |
| --- | --- | --- | --- |
| **Decide** | README | Curious and doubtful | Does it fit my machine, what do I get, what does it take, and what is the risk |
| **Install** | Quickstart, hardware guides, setup pages | Careful, maybe nervous | One action at a time, and how to tell that it worked |
| **Make coffee** | Home, live view, sounds, notifications | Hands busy, seconds to spare | What is happening and what to do, in one glance |
| **Dial in** | Presets, Shots, live chart | Curious, cup in hand | What each value does to the coffee, when to change it, and which way |
| **Make it yours** | Other settings, Admin, integrations | Focused, wants to finish | What changes, and any side effect that would surprise them |
| **Get an update** | Changelog, the release page, the update window | Curious, and a little wary of change | What they get, why they'll like it, and what to watch out for |
| **Fix a problem** | Errors, Diagnostic, Troubleshooting | Annoyed, maybe without coffee | What went wrong, what to do now, and whether they can still brew |

Short is right for **Make coffee**. It can be wrong for **Dial in**, where a
hint that saves ten words but leaves someone guessing has failed. We made that
mistake once: hints were shortened to save space and became harder to
understand.

**Decide** needs the full list of features, grouped so it's easy to scan. Someone
choosing this project looks for the one feature they care about, and a summary
hides it. We made that mistake too.

## How a text gets made

### 1. Find the moment

Name the screen, the moment and the profile. Write down the one question this
person has here. If you can't name the question, you may not need the text.

### 2. Collect the facts

Check in the code or the canonical guide what the feature really does. List
what the reader would be upset not to know:

- what happens to their coffee, and from which shot
- side effects on the machine, the scale or their battery
- data they could lose, and who can see it
- heat, water, and anything they can't undo

### 3. Try to need fewer words

Look at the screen before you write. A better label, a sensible default, a unit
beside the field or a different order often removes the need for a hint. If two
names on the screen mean almost the same thing, fix the names.

Then give each remaining fact one place:

| Place | What goes there |
| --- | --- |
| Label | What it is |
| Hint | What it does for you, and any surprise |
| Message | What just happened and what to do |
| Guide | How it works, rare cases and exact numbers |

### 4. Write it

Follow **Writing for people**. For a warning, a setup step or the first lines of
a README, write three different versions and choose. The first one tends to
follow the code.

Then read it aloud. If you stop at every comma, or hear one short sentence after
another, join the ideas and try again. Circle each name we invented and ask
whether this reader has met it before this point. If not, say what it does.

### 5. Check what was lost

When you replace a text, compare it with the old one fact by fact. Each fact
that is gone needs a reason: the screen already shows it, it now lives in a
guide, or nobody needs it. If it moved to a guide, check that it's there.

### 6. Read it on the screen

Open the page with `./scripts/dev preview` at phone size and read the whole
screen from top to bottom, not only your sentence. On a fresh clone the preview
only opens Home, so read the other pages on a controller. Look for:

- the same thing said twice
- two names for one thing
- a text that is wrong when the scale, the network or the machine is missing
- a line that no longer fits once it's translated

### 7. Try it on someone new

You know what you meant, so you can't judge your own text. Every rewrite needs a
reader who hasn't seen the code, these rules or the discussion. It can be a person
or a new AI session that gets only the text and its screen. Ask the reader to
prove that it fails:

1. What is this for, and what will happen to my coffee if I change it?
2. What would I do now?
3. Which words haven't I met before?
4. Which other text on these screens says something different?
5. Which sentences would nobody say aloud?

A wrong answer is a fault in the text, never in the reader. Check each complaint
against the code before you act on it, because the reader can't know the facts.
Fix the text and give it to the reader again. When the same fault appears three
times, add the principle that would have prevented it to AGENTS.md.

The maintainer approves the README, the setup pages, the warnings and anything new
on Home.

### 8. Run the checks

`scripts/check_writing.py` finds semicolons, internal words and sentences that
are too long. Every gate runs it on the whole README and on each paragraph you
changed in a user guide, so older paragraphs improve as you touch them.
`./scripts/dev test web` runs the same rules on every Web UI text, which also
has to stay under 250 characters.

A guide counts as a user guide when the README or the
[documentation index](README.md) links to it, outside their developer and legal
sections. A new guide is checked as soon as it's linked.

The check can't tell whether a text helps, so passing it doesn't replace steps 6
and 7.

### 9. Learn from questions

When someone asks something a text should have answered, fix the text. If the
question shows that a profile or a moment here is wrong, fix this guide too.

### 10. Report what changed

End every text change with this report, in your final reply and in the pull
request. It lets the maintainer see that the steps were followed and catch a
loss before it's published.

1. **Reader and moment.** For each screen or document: who reads it, when, and
   the question it answers.
2. **Before and after.** A table with every text you changed, added or removed.
   When a whole section goes, list what it held, item by item. "Shortened" isn't
   enough.
3. **Facts removed.** Each fact that is gone, why, and where it lives now. Write
   "none" if you compared them and nothing was lost.
4. **Checked.** What you saw on screen, what a new reader understood, and what
   you couldn't check.
5. **To approve.** The README, setup, warning and Home texts that wait for the
   maintainer.

If the table has more than about 20 rows, put it in a file, link it, and show the
rows that need approval in the reply.

The gate reminds you when a change touches these texts. It can't read your
report, so a missing one is a reason to reject the change.

## How much of this to do

| Change | Steps |
| --- | --- |
| Fix a typo | 6 and 8 |
| Change a word | 1, 2, 5, 6, 8 and 10 |
| Rewrite a text | 1, 2, 4 to 8, and 10 |
| Add a setting or a message | 1 to 8, and 10 |
| New screen, README, setup or warning | All of them |

Work on a whole screen at a time. A list of texts out of context hides
repetition and missing facts.

## Texts to imitate

When you're not sure how something should sound, read these first. The subject is
the reader or the shot, there's one consequence you can picture, and the "because"
is about coffee.

- **README:** Stop every espresso shot at the weight you want, on the machine you
  already have.
- **Warning:** Your scale's battery is almost empty. Charge it before your next
  shot, because if it runs out halfway the shot may not stop at your target.
- **Reminder:** No cleaning recorded yet. Cleaning once a week keeps old coffee
  oils out of your shots.
- **Advice:** Changing the grind won't fix shots that vary this much. Weigh each
  dose and check your puck prep, or widen your window.
- **Setting:** Lets a fast shot run a few grams longer so it tastes less sour.
  Grinding finer fixes the cause.
- **Step:** You'll need a blind basket and espresso machine cleaner. Empty the drip
  tray before you start, because the cleaning water drains into it.
- **Reassurance:** You can reset the password at the machine. You'll keep your
  recipes and shots, but you'll have to set up Wi-Fi again.

## Changelog entries

An update asks people to change something that already makes good coffee. The entry has to
earn that trust, and it should be a pleasure to read. The rules are in **Make a changelog
feel like good news** in [AGENTS.md](../AGENTS.md).

### How it sounds

It sounds like one person talking to another, never like a product talking about itself.

| Habit | Like this | Not like this |
| --- | --- | --- |
| The title is something to enjoy | Go back to an older version. | Version downgrade support |
| The news comes first, in one breath | You can now install an older version from the Web UI. | It is now possible to perform installations of previous versions. |
| Then the moment they know | Until now, that meant opening your machine to reach the USB port. | This was previously a limitation. |
| A question, answered right away | Changed your mind? Flick the paddle once more and the machine stays on. | The operation can be cancelled by means of a second flick. |
| A dry aside, once | That's a lot of work for a change of heart. | An amazing new experience!!! |
| Plain honesty | So far it has been tested only on a Linea Micra. | Works on La Marzocco machines. |
| No jokes near a risk | It can damage your settings, so write down your recipes first. | What could possibly go wrong? |

Most sentences have around thirteen words. Follow a long one with a short one. If three
items in a row begin the same way, rewrite the second.

### Write it

1. List what changed, and beside each change write who notices it and when. Leave out
   anything nobody would notice.
2. Write each item as `- **Title.** First sentence.` and add one to three more sentences.
   The Web UI shows the whole entry, but versions before 2.9.10 show only the title and
   the first sentence of eight items. If the story comes first there, people read about a
   problem and never learn that it's solved. Put every risk among the first items, because
   an entry of more than about 10 KB is cut at the end there. On GitHub it's always whole.
3. Check the risks one by one against the guide, and name each one in the first sentence of
   its item. A friendly entry that hides one is worse than a dry one.
4. Write the opening last, in one to three sentences for a small version and a short
   paragraph for a big one. Begin with the best news, not with the version number. You can
   also write between the items or close with a few words.
5. Read it aloud. Then ask someone who hasn't seen it: "Do you know what you get? Do you
   feel like updating? Did any sentence scold you?"

`scripts/check_changelog.py` checks what a program can: the opening, the titles, that each
item talks to the reader, and words that shut a door, such as "refused" or "must".
`validate` runs it on the entries you changed, and `release` on the version it packages, even
with `--force`. It also applies the rules of `scripts/check_writing.py`.

### An item, before and after

> **Dry.** A nudged cup no longer lowers your yield: if the weight drops while the last drips
> fall or after they settle, the shot now keeps the weight from before the drop. Before, a
> small drop was saved as your yield, so a shot that hit its target could look short.

> **Ours.** Reach for your cup a little early. Your shot now keeps its yield when you nudge
> the cup during the last drips or right after them. Until now, a shot that hit its target
> could look short because of it. Good coffee makes people impatient.

Both say the same. The second one starts with something the reader does every morning, gives
the news in one sentence, and only then explains what used to happen.

## Example: Drip correction

**Moment:** Dial in. **Profile:** coffee geek. **Question:** should I change this
number, and to what?

> **Too much.** Coffee allowed for after the stop on top of what the flow
> already predicts, so it can be much smaller than the drip you see, even zero.
> The value you set is used from your next shot, then adjusts itself with every
> shot; if your next 3 shots agree on a different amount, it moves there
> straight away. Not sure? Leave it as it is: it finds its own value.

> **Too little.** How many grams to allow for after the stop. It can be less than
> the drip you see. If you're not sure, leave it alone and it will adjust with
> every shot.

The second one is easy to read, but it hides why the number can be small and
when a change takes effect.

> **Right for the moment.** This adjusts with every shot, so you can leave it alone.
> It isn't the weight of the drips but a small correction on top, so a value near
> zero is normal. If you change it, the new value applies from your next shot.

What happens when three shots agree stays in the
[brew by weight guide](features/brew-by-weight.md).
