# Writing for the people who use it

This guide says who reads our texts, what they are doing at that moment, and
how a text gets made. Follow it for anything a person reads: the Web UI, the
companion's page, notifications, the README files and the user guides.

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
| **Fix a problem** | Errors, Diagnostic, Troubleshooting | Annoyed, maybe without coffee | What went wrong, what to do now, and whether they can still brew |

Short is right for **Make coffee**. It can be wrong for **Dial in**, where a
hint that saves ten words but leaves someone guessing has failed. We made that
mistake once: hints were shortened to save space and became harder to
understand.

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

Give the screen to a reader who hasn't seen the code or the discussion. It can
be a person or a new AI session with only the screen. Ask:

1. What is this for?
2. What will happen if you change it?
3. What would you do now?

A wrong answer is a fault in the text. The maintainer approves the README, the
setup pages, the warnings and anything new on Home.

### 8. Run the checks

`./scripts/dev test web` finds semicolons, internal words and texts that are too
long. It can't tell whether a text helps, so passing it doesn't replace steps 6
and 7.

### 9. Learn from questions

When someone asks something a text should have answered, fix the text. If the
question shows that a profile or a moment here is wrong, fix this guide too.

## How much of this to do

| Change | Steps |
| --- | --- |
| Fix a typo or swap a word | 6 and 8 |
| Rewrite a text | 1, 2, 4, 5, 6 and 8 |
| Add a setting or a message | 1 to 6, and 8 |
| New screen, README, setup or warning | All of them |

Work on a whole screen at a time. A list of texts out of context hides
repetition and missing facts.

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

> **Right for the moment.** You rarely need to change this, because it adjusts
> with every shot. It's only a fine-tune on top of what the flow predicts, so a
> value near zero is normal. A new value applies from your next shot.

What happens when three shots agree stays in the
[brew by weight guide](features/brew-by-weight.md).
