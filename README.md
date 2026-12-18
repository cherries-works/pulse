# Pulse

Lightweight Linux system monitoring, written in C.

A fast, simple, and efficient monitoring system that just works.

[Features](#features) · [Install](#installation) · [Remote](#remote-monitoring) · [API](#api) · [Contributing](#contributing)

---

Pulse collects system metrics directly from Linux and exposes them through a minimal web dashboard. The simplicity, such as no accounts, or no setup is not a design flaw, its the goal of Pulse.

It reads everything from `/proc` and `/sys`, so there is nothing to install next to it. The HTTP server is written from scratch, serves a single lightweight page, and consumes little to no RAM.

![Pulse Dashboard](./assets/dashboard.png)
![Pulse Graph](./assets/graph.png)

## Table of Contents

1. [Features](#features)
2. [Installation](#installation)
3. [Running](#running)
4. [Remote monitoring](#remote-monitoring)
5. [API](#api)
6. [Contributing](#contributing)
7. [Philosophy](#philosophy)
8. [Roadmap](#roadmap)
9. [License](#license)

## Features

- CPU usage
- Memory usage
- Disk usage
- Disk I/O statistics
- Network statistics
- Load averages
- Running processes, sortable by CPU and RAM
- Hostname and uptime
- Built-in web dashboard
- Historical metrics with graphs
- JSON API for everything the dashboard shows
- Hub that sshes into servers, starts Pulse there and watches them

## Installation

### Quick

```bash
$ curl -fsSL https://cherries.works/install/pulse.sh | sh
$ pulse
```

### Build from Source

```bash
$ git clone https://github.com/cherries-works/pulse.git
$ cd pulse
$ make
$ ./dist/pulse
```

Requires a C compiler and make. No other dependencies.

## Running

To start the dashboard, add the `--web` flag:

```bash
$ pulse --web
```

By default Pulse runs on:

```
http://localhost:8383
```

The port can be changed with `--port [number]`.

## Remote monitoring

Pulse can act as a hub: one machine watches any number of remote servers over ssh. The hub logs into each node with saved ssh credentials, starts Pulse there if it is not running yet, and then polls its API for metrics — nothing to set up on the server besides having Pulse installed.

### Add nodes

On the watcher machine, save each node with its ssh login:

```bash
$ pulse remote --add 192.168.1.10 --username mert --password secret
```

Nodes are stored in `~/.cherries-works/pulse/hub.toml` (created with `0600` permissions, passwords in plain text). Repeat `--add` for as many nodes as you want.

### Watch

With nodes saved, `pulse remote` alone is the watcher:

```bash
$ pulse remote
Cherries Pulse (Hub) ────── 1 Nodes(s) ────── Refresh: 1s ──────
      Node                  Host                 CPU                  RAM                  Load      Status
┌──────────────────────────────────────────────────────────────────────────────────────────────────────────────┐
│ 1   127.256.5.1:8383      -                    3.4%                 12.4%                0.6       online    │ 
└──────────────────────────────────────────────────────────────────────────────────────────────────────────────┘
```

When a node's API is not reachable, the hub connects over ssh (using `sshpass` and `ssh`) and runs `pulse monitor --web --headless` on the node in the background, then keeps polling. Unreachable nodes are shown as `offline` and keep being retried.

You can also watch a single node without saving it:

```bash
$ pulse remote 192.168.1.10 --username mert --password secret
```

### Managing nodes

```bash
$ pulse remote --list              # list saved nodes
$ pulse remote --remove 192.168.1.10
```

### Options

```bash
$ pulse remote --add 192.168.1.10 --ssh-port 2222   # node's sshd port (default: 22)
$ pulse remote --add 192.168.1.10 --port 9000       # node's API port (default: 8383)
$ pulse remote --sleep 5                            # seconds between updates (default: 1)
```

Note: the hub talks to the node's API port directly, so the node's API port must be reachable from the watcher (only the bootstrap happens over ssh). The API port is not opened through an ssh tunnel yet.

## API

All metrics are available as JSON, so Pulse works just as well as a data source for your own tooling as it does as a dashboard.

### Current metrics

```http
GET /api/metrics
```

Example response:

```json
{
  "error": null,
  "success": true,
  "timestamp": 1781131285,
  "cpu": {
    "idle": 9096832,
    "total": 9973308,
    "processes": 30307
  },
  "process_count": 250,
  "memory": {
    "available": 9560580,
    "total": 16141972
  },
  "disk": {
    "available": 70075166720,
    "total": 97574191104,
    "reads": 283625,
    "writes": 0
  },
  "network": {
    "rx": 195424940,
    "tx": 80206860
  },
  "load": {
    "load1": 1.87,
    "load5": 1.41,
    "load15": 1.17
  },
  "processes": [
    {
      "pid": 4503,
      "ram": 795660,
      "cpu": 10834,
      "cpu_usage": 1.23,
      "ram_usage": 3.02,
      "name": "pulse"
    }
  ],
  "hostname": "cherries",
  "uptime": 14625
}
```

The `cpu.processes` value is cumulative since boot. The top-level `process_count` is the current number of running processes.

### Historical metrics

```http
GET /api/history/{cpu | ram | disk}
```

Example response:

```json
{
  "error": null,
  "success": true,
  "timestamp": 1783110731,
  "data": [
    {
      "timestamp": 1783110719,
      "usage": 13.801922
    },
    {
      "timestamp": 1783110721,
      "usage": 14.735517
    }
  ]
}
```

## Contributing

cherries.works is open source and contributions are welcome. Bug reports, feature ideas, and pull requests are all appreciated.

See [CONTRIBUTING.md](CONTRIBUTING.md) to get started. Good first issues are marked with the `good first issue` label.

## Philosophy

Pulse aims to be the simplest way to set up monitoring:

- Fast
- Lightweight
- Self-hosted
- Easy to deploy
- Low resource usage

See [PHILOSOPHY.md](docs/PHILOSOPHY.md) for more information.

## Roadmap

- Hub dashboard showing all nodes in the web UI
- Tunnel node traffic through ssh (watch nodes behind firewalls)
- Broader Notifications
- Official packaging
- Docker Build
- Network and disk throughput
- Support for more operating systems

## License

MIT

<br>
<br>
<br>

<p align="center">
  <b>
    Thanks for using Pulse.
  </b>
  <br>
  <br>
  <img src="./assets/cherry.svg" alt="Cherry" width="200">
</p>