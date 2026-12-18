import assert from "node:assert/strict";
import { test } from "node:test";

import {
  createDeckWriter,
  deckHideView,
  deckMoveView,
  deckSelectActive,
  deckSetOptions,
  deckShowView,
  deckViewLabel,
  hiddenViewsByFamily,
  normalizeDisplayDeck,
} from "../src/utils/displayDeck.ts";

const BASE_DECK = normalizeDisplayDeck({
  revision: 4,
  customized: false,
  activeSlot: 0,
  activeView: "unraid_array_bay",
  views: ["unraid_array_bay", "unraid_container_wall", "overview"],
  enabledFamilies: ["unraid"],
  options: {
    autoSwitch: true,
    portBar: "always",
    autoCycleSec: 0,
    traceScale: "60s",
    contrast: "standard",
  },
});

test("aliases normalize to canonical view slugs and labels", () => {
  const normalized = normalizeDisplayDeck({
    ...BASE_DECK,
    activeView: "mac_mosaic",
    views: ["mac_pulse", "mac_mosaic", "desk_hub"],
  });
  assert.deepEqual(normalized.views, ["pulse", "mosaic", "desk_card"]);
  assert.equal(normalized.activeView, "mosaic");
  assert.equal(normalized.activeSlot, 1);
  assert.equal(deckViewLabel("mac_twin_dials"), "Twin Dials");
});

test("moving, showing, and hiding views preserve active selection and min-1 guard", () => {
  const movedDown = deckMoveView(BASE_DECK, 0, 1);
  assert.deepEqual(movedDown.views, ["unraid_container_wall", "unraid_array_bay", "overview"]);
  assert.equal(movedDown.activeSlot, 1);
  assert.equal(movedDown.activeView, "unraid_array_bay");
  assert.equal(movedDown.customized, true);

  const crossFamily = deckShowView(movedDown, "bambu_build_plate");
  assert.deepEqual(crossFamily.enabledFamilies, ["bambu", "unraid"]);

  const hidActive = deckHideView(BASE_DECK, "unraid_array_bay");
  assert.deepEqual(hidActive.views, ["unraid_container_wall", "overview"]);
  assert.equal(hidActive.activeView, "unraid_container_wall");

  const oneLeft = deckHideView(hidActive, "overview");
  assert.deepEqual(oneLeft.views, ["unraid_container_wall"]);
  const refused = deckHideView(oneLeft, "unraid_container_wall");
  assert.deepEqual(refused.views, ["unraid_container_wall"]);
});

test("selecting active view and updating options keep family metadata intact", () => {
  const selected = deckSelectActive(BASE_DECK, "overview");
  assert.equal(selected.activeView, "overview");
  assert.equal(selected.activeSlot, 2);

  const opts = deckSetOptions(selected, {
    autoSwitch: false,
    portBar: "auto",
    autoCycleSec: 30,
    traceScale: "peak",
    contrast: "night",
  });
  assert.deepEqual(opts.options, {
    autoSwitch: false,
    portBar: "auto",
    autoCycleSec: 30,
    traceScale: "peak",
    contrast: "night",
  });

  const transient = normalizeDisplayDeck({
    ...BASE_DECK,
    activeSlot: 1,
    activeView: "bambu_build_plate",
    views: ["mosaic", "pulse"],
  });
  assert.equal(transient.activeSlot, 1);
  assert.equal(transient.activeView, "pulse");
  assert.equal(transient.transientView, "bambu_build_plate");
  assert.equal(deckSetOptions(transient, { autoSwitch: false }).transientView, undefined);

  const groups = hiddenViewsByFamily(BASE_DECK);
  assert.equal(groups[0].family, "unraid");
  assert.ok(groups.some(g => g.family === "bambu"));
});

test("createDeckWriter coalesces concurrent edits and reloads on -32009 revision conflict", async () => {
  const sent = [];
  let shown = BASE_DECK;
  const errors = [];
  let resolveFirst;

  const writer = createDeckWriter({
    send: payload => {
      sent.push(payload);
      if (sent.length === 1) {
        return new Promise(resolve => {
          resolveFirst = resolve;
        });
      }
      if (sent.length === 2) {
        return Promise.resolve({
          ok: true,
          deck: { ...shown, revision: 6, customized: true },
        });
      }
      return Promise.resolve({ ok: false, conflict: true, error: "conflict" });
    },
    reload: () =>
      Promise.resolve({
        ...BASE_DECK,
        revision: 11,
        customized: true,
        activeView: "bambu_thermals",
        views: ["bambu_thermals", "overview"],
      }),
    show: next => {
      shown = next;
    },
    succeeded: () => {},
    failed: msg => errors.push(msg),
  });

  writer.read(BASE_DECK);
  const step1 = deckSelectActive(BASE_DECK, "overview");
  const step2 = deckShowView(step1, "bambu_build_plate");
  const step3 = deckSetOptions(step2, { contrast: "high" });

  writer.writeDeck(step1);
  assert.deepEqual(sent[0], { expectedRevision: 4, activeView: "overview" });
  writer.writeDeck(step2);
  writer.writeDeck(step3);
  assert.equal(sent.length, 1);

  resolveFirst({ ok: true, deck: { ...step1, revision: 5, customized: false } });
  await new Promise(r => setTimeout(r, 10));

  assert.equal(sent.length, 2);
  assert.equal(sent[1].expectedRevision, 5);
  assert.equal(sent[1].options.contrast, "high");
  assert.equal(shown.revision, 6);

  writer.writeDeck(deckSelectActive(shown, "unraid_container_wall"));
  await new Promise(r => setTimeout(r, 10));
  assert.equal(shown.revision, 11);
  assert.equal(shown.activeView, "bambu_thermals");
  assert.equal(errors.length, 1);

  writer.resetDefaults();
  assert.deepEqual(sent[3], { reset: true, expectedRevision: 11 });
});

test("normalizeDisplayDeck safely ignores non-string entries and embedded NUL slugs", () => {
  const malformed = normalizeDisplayDeck({
    revision: 7,
    customized: true,
    activeSlot: 0,
    activeView: "pulse\0extra",
    transientView: { bad: true },
    views: [123, null, { slug: "pulse" }, "pulse\0extra", "mac_pulse\0tail", "mosaic"],
    enabledFamilies: [],
    options: null,
  });
  assert.deepEqual(malformed.views, ["mosaic"]);
  assert.equal(malformed.activeView, "mosaic");
  assert.equal(malformed.activeSlot, 0);
  assert.equal(malformed.transientView, undefined);
  assert.equal(malformed.options.autoSwitch, true);
  assert.equal(malformed.options.portBar, "always");

  const empty = normalizeDisplayDeck(null);
  assert.deepEqual(empty.views, ["overview"]);
  assert.equal(empty.activeView, "overview");
});
