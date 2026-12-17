const { execFile } = require('child_process');
const { join } = require('path');

const makeRequester = (directory, ttlSeconds) => {
  const args = [
    '-F', '/dev/null', '-T',
    '-o', 'BatchMode=yes',
    '-o', 'ConnectTimeout=3',
    '-o', 'StrictHostKeyChecking=yes',
    '-o', 'GlobalKnownHostsFile=/dev/null',
    '-o', `UserKnownHostsFile=${join(directory, 'known_hosts')}`,
    '-o', 'IdentitiesOnly=yes',
    '-i', join(directory, 'id_ed25519'),
    'linuxuser@149.28.98.141',
  ];
  let pending = 0;

  return (userId) => {
    if (pending >= 24) return Promise.reject(new Error('TURN signer busy'));
    pending += 1;
    return new Promise((resolve, reject) => {
      const options = { timeout: 4500, maxBuffer: 2048 };
      const child = execFile('/usr/bin/ssh', args, options, (error, stdout) => {
        pending -= 1;
        if (error) {
          reject(new Error('TURN signer unavailable'));
          return;
        }
        try {
          const { username, credential } = JSON.parse(stdout);
          const [expiry, subject, extra] = username.split(':');
          const remaining = Number(expiry) - Math.floor(Date.now() / 1000);
          if (subject !== userId || extra !== undefined || !/^\d+$/.test(expiry)
              || remaining < 60 || remaining > ttlSeconds + 30
              || typeof credential !== 'string' || !/^[A-Za-z0-9+/]{27}=$/.test(credential)) {
            throw new Error('Invalid TURN signer result');
          }
          resolve({ username, credential });
        } catch (_) {
          reject(new Error('Invalid TURN signer result'));
        }
      });
      child.stdin.on('error', () => {});
      child.stdin.end(`${userId}\n`);
    });
  };
};

module.exports = makeRequester;
