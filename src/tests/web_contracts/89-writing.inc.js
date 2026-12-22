{
  // The writing rules a machine can check ("Writing for people" in AGENTS.md),
  // over every English text. A finding is fixed by rewriting the text.
  const assert = require("assert").strict;
  const { spawnSync } = require("child_process");
  const check = (texts) =>
    spawnSync("python3", [path.join(sketchDir, "../scripts/check_writing.py"), "--texts"], {
      input: JSON.stringify(texts),
      encoding: "utf8",
    });

  const bad = check({ bad: "Control is busy; nothing was saved." });
  assert.equal(bad.status, 1, `the writing check must reject bad texts: ${bad.stderr}`);
  assert.match(bad.stdout, /^bad has a semicolon/);

  const texts = Object.entries(localeReference.strings).flatMap(([key, text]) =>
    typeof text === "string"
      ? [[key, text]]
      : Object.entries(text).map(([form, one]) => [`${key}.${form}`, one]),
  );
  const found = check(Object.fromEntries(texts));
  assert.equal(
    found.status,
    0,
    `rewrite these texts, see "Writing for people" in AGENTS.md:\n${found.stdout}${found.stderr}`,
  );
}
