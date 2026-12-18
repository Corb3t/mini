import assert from "node:assert/strict";
import { test } from "node:test";
import { eventsToCsv, verifyEventsChainClient } from "../src/utils/auditChain.ts";

const H0 = "0".repeat(64);
const H1 = "a".repeat(64);
const H2 = "b".repeat(64);
const H3 = "c".repeat(64);

function makeEvent(seq, prevHash, hash, action = "ping") {
  return {
    seq,
    unixSec: 1766000000 + seq,
    token: "tok",
    agent: "agent",
    model: "model",
    client: "client",
    mcpClient: "",
    role: "view",
    source: "lan",
    peer: "127.0.0.1",
    input: false,
    action,
    prevHash,
    hash,
  };
}

test("verifyEventsChainClient validates contiguous chain and rejects empty verification", () => {
  const empty = verifyEventsChainClient([]);
  assert.equal(empty.checked, 0);
  assert.equal(empty.verified, false);
  assert.equal(empty.intact, true);

  const valid = verifyEventsChainClient([
    makeEvent(3, H2, H3),
    makeEvent(2, H1, H2),
    makeEvent(1, H0, H1),
  ]);
  assert.equal(valid.checked, 3);
  assert.equal(valid.verified, true);
  assert.equal(valid.intact, true);
  assert.equal(valid.hasGaps, false);
  assert.equal(valid.brokenSeq, 0);
});

test("verifyEventsChainClient detects breaks, duplicates, gaps, short hashes, and non-hex hashes", () => {
  const broken = verifyEventsChainClient([
    makeEvent(2, "f".repeat(64), H2),
    makeEvent(1, H0, H1),
  ]);
  assert.equal(broken.intact, false);
  assert.equal(broken.verified, false);
  assert.equal(broken.brokenSeq, 2);

  const dup = verifyEventsChainClient([
    makeEvent(2, H1, H2),
    makeEvent(2, H1, H2),
    makeEvent(1, H0, H1),
  ]);
  assert.equal(dup.intact, false);
  assert.equal(dup.brokenSeq, 2);

  const gapStrict = verifyEventsChainClient([
    makeEvent(3, H2, H3),
    makeEvent(1, H0, H1),
  ]);
  assert.equal(gapStrict.intact, false);
  assert.equal(gapStrict.hasGaps, true);
  assert.equal(gapStrict.verified, false);
  assert.equal(gapStrict.brokenSeq, 3);

  const gapFiltered = verifyEventsChainClient(
    [makeEvent(3, H2, H3), makeEvent(1, H0, H1)],
    { allowGaps: true },
  );
  assert.equal(gapFiltered.intact, true);
  assert.equal(gapFiltered.hasGaps, true);
  assert.equal(gapFiltered.verified, false);

  const shortHash = verifyEventsChainClient([makeEvent(1, H0, "abcd")]);
  assert.equal(shortHash.intact, false);
  assert.equal(shortHash.brokenSeq, 1);

  const nonHex = verifyEventsChainClient([makeEvent(1, H0, "z".repeat(64))]);
  assert.equal(nonHex.intact, false);
  assert.equal(nonHex.brokenSeq, 1);
});

test("eventsToCsv escapes spreadsheet formula prefixes", () => {
  const csv = eventsToCsv([makeEvent(1, H0, H1, "=cmd|' /C calc'!A0")]);
  assert.ok(csv.includes("'=cmd|"));
});
