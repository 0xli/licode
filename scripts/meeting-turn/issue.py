"""Restricted SSH command. Issue one Oracle TURN credential per invocation."""

import base64
from hashlib import sha1, sha256
import hmac
import json
from pathlib import Path
import os
import re
import signal
import sqlite3
import sys
import time


SITES = {'snoopy', 'shanghai'}
USER_ID = re.compile(rb'[1-9A-HJ-NP-Za-km-z]{32,60}|0x[a-fA-F0-9]{40}')
TTL_SECONDS = 86400


def admit(db, site, user_id, now):
    minute = now // 60
    hour = now // 3600
    subject = sha256(user_id).hexdigest()
    limits = [
        ('site-minute', minute, '', 60),
        ('site-hour', hour, '', 600),
        ('user-minute', minute, subject, 10),
    ]
    db.execute('BEGIN IMMEDIATE')
    db.execute('''CREATE TABLE IF NOT EXISTS grants (
        site TEXT, kind TEXT, window INTEGER, subject TEXT, total INTEGER,
        PRIMARY KEY (site, kind, window, subject)
    )''')
    for kind, window, key, count in limits:
        db.execute('DELETE FROM grants WHERE site = ? AND kind = ? AND window < ?',
                   (site, kind, window))
        row = db.execute('SELECT total FROM grants WHERE site=? AND kind=? AND window=? AND subject=?',
                         (site, kind, window, key)).fetchone()
        if row and row[0] >= count:
            db.rollback()
            return False
        db.execute('''INSERT INTO grants VALUES (?, ?, ?, ?, 1)
                     ON CONFLICT (site, kind, window, subject)
                     DO UPDATE SET total=total+1''', (site, kind, window, key))
    db.commit()
    return True


def main():
    site, = sys.argv[1:]
    if site not in SITES or os.environ.get('SSH_ORIGINAL_COMMAND'):
        return 1
    signal.alarm(8)
    user_id = sys.stdin.buffer.read(64).removesuffix(b'\n')
    if not USER_ID.fullmatch(user_id):
        return 1
    directory = Path.home() / '.config' / 'licode'
    key_file = directory / 'oracle-turn.secret'
    if key_file.stat().st_mode & 0o077:
        return 1
    key = key_file.read_bytes().strip()
    if not key:
        return 1
    os.umask(0o077)
    now = int(time.time())
    with sqlite3.connect(directory / 'meeting-turn-grants.sqlite', timeout=3) as db:
        if not admit(db, site, user_id, now):
            return 1
    username = str(now + TTL_SECONDS).encode() + b':' + user_id
    credential = base64.b64encode(hmac.digest(key, username, sha1)).decode()
    print(json.dumps({'username': username.decode(), 'credential': credential}))
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, sqlite3.Error, ValueError):
        sys.exit(1)
