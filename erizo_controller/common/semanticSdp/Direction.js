const Enum = require('./Enum');

const Direction = Enum('SENDRECV', 'SENDONLY', 'RECVONLY', 'INACTIVE');

Direction.byValue = direction => Direction[direction.toUpperCase()];

/**
* Get Direction name
* @memberOf Direction
* @param {Direction} direction
* @returns {String}
*/
Direction.toString = (direction) => {
  switch (direction) {
    case Direction.SENDRECV:
      return 'sendrecv';
    case Direction.SENDONLY:
      return 'sendonly';
    case Direction.RECVONLY:
      return 'recvonly';
    case Direction.INACTIVE:
      return 'inactive';
    default:
      return 'unknown';
  }
};

Direction.reverse = (direction) => {
  switch (direction) {
    case Direction.SENDRECV:
      return Direction.SENDRECV;
    case Direction.SENDONLY:
      return Direction.RECVONLY;
    case Direction.RECVONLY:
      return Direction.SENDONLY;
    case Direction.INACTIVE:
      return Direction.INACTIVE;
    default:
      return Direction.SENDRECV;
  }
};

// An answer can only send what the offer can receive, and vice versa.
Direction.answer = (local, offer) => {
  const allowed = Direction.reverse(offer);
  if (local === Direction.SENDRECV) return allowed;
  if (allowed === Direction.SENDRECV || local === allowed) return local;
  return Direction.INACTIVE;
};

module.exports = Direction;
