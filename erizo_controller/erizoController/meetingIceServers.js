const { createHmac } = require('crypto');
const { readFileSync } = require('fs');
const { homedir } = require('os');
const { join } = require('path');

const ttlSeconds = 24 * 60 * 60;
const relayUrls = [
  'turn:rsp.beagle.chat:3478?transport=udp',
  'turn:rsp.beagle.chat:3478?transport=tcp',
  'turns:turn.beagle.chat:443?transport=tcp',
];
const stunUrl = 'stun:rsp.beagle.chat:3478';
const carrierIdPattern = /^[1-9A-HJ-NP-Za-km-z]{32,60}$/;
const walletIdPattern = /^0x[a-f0-9]{40}$/i;

const createMeetingIceServers = (log) => {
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
    if (!secret || typeof userId !== 'string' ||
        !(carrierIdPattern.test(userId) || walletIdPattern.test(userId))) return [stun];

    const expiry = Math.floor(Date.now() / 1000) + ttlSeconds;
    const username = `${expiry}:${userId}`;
    const credential = createHmac('sha1', secret).update(username).digest('base64');
    return [{ urls: relayUrls, username, credential }, stun];
  };
};

module.exports = createMeetingIceServers;
