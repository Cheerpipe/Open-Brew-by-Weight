{
  // The writing rules a machine can check ("Writing for people" in AGENTS.md),
  // over every English text. A finding is fixed by rewriting the text.
  const assert = require("assert").strict;
  const rules = [
    [/;/, "has a semicolon: write two sentences"],
    [/(^|[.] )(On|Off): /, "explains On and Off like a manual: say what people get"],
    [
      /\b(could|did|does|do|is|are|was|has|have|will) not\b|\bcannot\b/i,
      "sounds stiff: use a contraction",
    ],
    [
      /\b(cycles?|extractions?|activator|control is busy|master switch)\b/i,
      "uses an internal word: see the word table",
    ],
    [/\bdevice'?s? (password|name)\b/i, 'calls the controller a device: say "controller"'],
    [/\bsoftap\b|spare slot/i, "names something people never see"],
  ];
  const problems = (text) =>
    text.split(/\||\n+/).flatMap((part) => {
      const sentences = part.split(/(?<=[.!?])\s+/);
      return [
        ...rules.filter(([pattern]) => pattern.test(part)).map(([, why]) => why),
        ...(part.split("(").length !== part.split(")").length
          ? ["has an open parenthesis: it looks cut off"]
          : []),
        ...(sentences.length > 5 || part.length > 250
          ? ["is too long: keep what people need now"]
          : []),
        ...(sentences.some((one) => one.split(/\s+/).length > 30)
          ? ["has a sentence of more than 30 words"]
          : []),
      ];
    });

  assert.deepEqual(problems("Couldn't save the preset. Try again."), []);
  for (const bad of [
    "Control is busy; nothing was saved.",
    "On: keeps a copy. Off: it doesn't.",
    "Could not save.",
    "Paddle limit must be at least (",
    "Wait for the cycle to end.",
    "Enter the device password.",
    "word ".repeat(31).trim(),
  ]) {
    assert(problems(bad).length, `the writing check must reject: ${bad}`);
  }

  const found = Object.entries(localeReference.strings).flatMap(([key, text]) =>
    (typeof text === "string" ? [text] : Object.values(text)).flatMap((form) =>
      problems(form).map((why) => `${key} ${why}: ${form}`),
    ),
  );
  assert.deepEqual(
    found,
    [],
    `rewrite these texts, see "Writing for people" in AGENTS.md:\n${found.join("\n")}`,
  );
}
