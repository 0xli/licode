"use strict";

const { generateKeyPairSync, randomBytes, sign } = require("node:crypto");

const issuer = "https://rsp.beagle.chat";
const relay = "turns:turn.beagle.chat:443?transport=tcp";
const refreshMarginMs = 5 * 60 * 1000;
const retryMs = 30 * 1000;
const alphabet = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";

function base58(bytes) {
  let n = BigInt("0x" + bytes.toString("hex"));
  let text = "";
  for (; n > 0n; n /= 58n) text = alphabet[Number(n % 58n)] + text;
  for (const byte of bytes) {
    if (byte !== 0) break;
    text = "1" + text;
  }
  return text;
}

function createIssuerIdentity() {
  const { publicKey, privateKey } = generateKeyPairSync("ed25519");
  const publicBytes = Buffer.from(publicKey.export({ format: "jwk" }).x, "base64url");
  return { privateKey, self: { method: "solana-ed25519", id: "solana:mainnet:" + base58(publicBytes) } };
}

async function mint(identity = createIssuerIdentity()) {
  const { self, privateKey } = identity;
  const timestamp = Date.now();
  const nonce = randomBytes(18).toString("base64url");
  const transcript = ["RSP-TURN/1", issuer, "", `${self.method}:${self.id}`, String(timestamp), nonce].join("\n");
  const response = await fetch(issuer + "/v1/turn-credentials", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    redirect: "error",
    signal: AbortSignal.timeout(10000),
    body: JSON.stringify({
      self, timestamp, nonce,
      proof: { type: self.method, value: sign(null, Buffer.from(transcript), privateKey).toString("base64url") },
    }),
  });
  if (!response.ok) throw new Error(`TURN issuer HTTP ${response.status}`);
  const { username, credential, expiresAt } = await response.json();
  if (typeof username !== "string" || !username || typeof credential !== "string" || !credential ||
      !Number.isSafeInteger(expiresAt) || expiresAt <= Date.now() + refreshMarginMs) {
    throw new Error("TURN issuer returned an invalid credential");
  }
  return { entry: { urls: relay, username, credential }, expiresAt };
}

function install(controller) {
  let base = controller.iceServers;
  let cached;
  let identity;
  let fetching = false;
  let retryAt = 0;
  const renew = () => {
    if (fetching || Date.now() < retryAt || (cached && cached.expiresAt > Date.now() + refreshMarginMs)) return;
    fetching = true;
    identity ??= createIssuerIdentity();
    mint(identity).then((fresh) => {
      cached = fresh;
      retryAt = 0;
      console.info("[turn-tls] refreshed short-lived relay credential");
    }, () => {
      retryAt = Date.now() + retryMs;
      console.warn("[turn-tls] refresh failed; existing relay options kept");
    }).finally(() => { fetching = false; });
  };
  let timer;
  Object.defineProperty(controller, "iceServers", {
    configurable: true,
    enumerable: true,
    get() {
      if (!timer) timer = setInterval(renew, retryMs).unref();
      renew();
      return cached && cached.expiresAt > Date.now() && Array.isArray(base)
        ? [...base, cached.entry]
        : base;
    },
    set(value) {
      base = Array.isArray(value) ? value.filter((entry) => entry !== cached?.entry) : value;
    },
  });
}

module.exports = { install, mint };
