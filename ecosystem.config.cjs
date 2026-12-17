const ROOT = "/home/linuxuser/licode";
const NODE = `${ROOT}/build/libdeps/nvm/versions/node/v20.18.1/bin/node`;
const NODE_BIN = `${ROOT}/build/libdeps/nvm/versions/node/v20.18.1/bin`;
const PATH = `${NODE_BIN}:${process.env.PATH || "/usr/bin:/bin"}`;
const LD_LIBRARY_PATH = [
  `${ROOT}/erizo/build/release/erizo`,
  `${ROOT}/build/libdeps/build/lib`,
].join(":");

module.exports = {
  apps: [
    {
      name: "nuve",
      script: "nuve.js",
      cwd: `${ROOT}/nuve/nuveAPI`,
      interpreter: NODE,
      exec_mode: "fork",
      instances: 1,
      watch: false,
      autorestart: true,
      max_restarts: 20,
      restart_delay: 2000,
      env: { PATH },
    },
    {
      name: "erizoController",
      script: "erizoController.js",
      cwd: `${ROOT}/erizo_controller/erizoController`,
      interpreter: NODE,
      exec_mode: "fork",
      instances: 1,
      watch: false,
      autorestart: true,
      max_restarts: 20,
      restart_delay: 4000,
      env: { PATH },
    },
    {
      name: "erizoAgent",
      script: "erizoAgent.js",
      cwd: `${ROOT}/erizo_controller/erizoAgent`,
      interpreter: NODE,
      exec_mode: "fork",
      instances: 1,
      watch: false,
      autorestart: true,
      max_restarts: 20,
      restart_delay: 3000,
      env: {
        PATH,
        LD_LIBRARY_PATH,
        ERIZO_HOME: `${ROOT}/erizo/`,
      },
    },
  ],
};
