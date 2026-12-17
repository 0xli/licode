const { createHmac } = require('crypto');
const { existsSync, readFileSync } = require('fs');
const { homedir } = require('os');
const { join } = require('path');
const makeRequester = require('./requestMeetingTurn');

const ttlSeconds = 24 * 60 * 60;
const relayUrls = [
  'turn:rsp.beagle.chat:3478?transport=udp',
  'turn:rsp.beagle.chat:3478?transport=tcp',
  'turns:turn.beagle.chat:443?transport=tcp',
];
const stunUrl = 'stun:rsp.beagle.chat:3478';
const carrierIdPattern = /^[1-9A-HJ-NP-Za-km-z]{32,60}$/;
const walletIdPattern = /^0x[a-f0-9]{40}$/i;

const isUserId = userId => typeof userId === 'string' &&
  (carrierIdPattern.test(userId) || walletIdPattern.test(userId));

const createMeetingIceServers = (log) => {
  const requesterDirectory = join(homedir(), '.config', 'licode', 'meeting-turn-issuer');
  if (existsSync(join(requesterDirectory, 'id_ed25519'))) {
    const requestTurn = makeRequester(requesterDirectory, ttlSeconds);
    return async (userId) => {
      const stun = { urls: stunUrl };
      if (!isUserId(userId)) return [stun];
      try {
        const credential = await requestTurn(userId);
        return [{ urls: relayUrls, ...credential }, stun];
      } catch (_) {
        log.warn('message: meeting TURN signer unavailable, using STUN only');
        return [stun];
      }
    };
  }

  const secretFile = process.env.LICODE_TURN_SECRET_FILE ||
    join(homedir(), '.config', 'licode', 'oracle-turn.secret');
  let secret;
  try {
    secret = readFileSync(secretFile, 'utf8').trim();
  } catch (error) {
    log.warn('message: could not load the meeting TURN secret, using STUN only');
  }
  if (secret === '') log.warn('message: the meeting TURN secret is empty, using STUN only');

  return (userId) => {
    const stun = { urls: stunUrl };
    if (!secret || !isUserId(userId)) return [stun];

    const expiry = Math.floor(Date.now() / 1000) + ttlSeconds;
    const username = `${expiry}:${userId}`;
    const credential = createHmac('sha1', secret).update(username).digest('base64');
    return [{ urls: relayUrls, username, credential }, stun];
  };
};

module.exports = createMeetingIceServers;
