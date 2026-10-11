# Mini Project 2

Mini-project 2 from CS3.301 Operating Systems and Networks, Monsoon 2026

## networking

### Build

```bash
cd networking
make all      # builds tempest/tempest and mastermind/mastermind
make clean
```

### tempest

```bash
tempest <city>
tempest <city> --raw
```

#### Design

- File breakdown:
    - `tempest.c`: Handles CLI argument parsing, flag validation (`--raw`), overall 10-second deadline tracking, and top-level program execution.

    - `client.c`: Handles DNS hostname resolution via `getaddrinfo()`, establishing non-blocking TCP connections via `poll()`, and enforcing socket I/O deadlines 
    (`sendall` and `recv_response`).

    - `http.c`: Handles URL space-encoding (`%20`), constructing HTTP/1.1 request messages, extracting response headers, parsing HTTP status codes, and formatting output for normal and `--raw` modes.

- Response reading: Dynamically accumulates incoming bytes into a heap-allocated buffer resized via `realloc()` within a `poll()` event loop until the remote server closes the connection (`recv()` returns `0`) or the 10-second deadline expires.

- Invalid location detection: Inspects the HTTP status code in the initial HTTP response line using `sscanf()`. Any non-200 status code (such as 404 or 500) triggers the `tempest: invalid location` error written to `stderr`, unless overriden by the `--raw` flag.

#### Changed defaults

none

#### Assumptions

- City names containing spaces must be passed as a single shell argument enclosed in quotes (e.g. `"New York"`) or backslash-escaped (e.g. `New\ York`).

- Any HTTP response status code other than `200 OK` is treated as an invalid location.

- When `--raw` is provided, it takes precedence over normal status code error handling: the raw HTTP request line, request headers, response headers, and response body are printed as received before terminating, even if the status code indicates an error or invalid location.

#### Known bugs

none known

### mastermind

```bash
mastermind [--cost-cutting] [--log]
```

#### Design

- `mastermind.c`: Entry point and top-level execution. Parses CLI flags (`--cost-cutting`, `--log`), manages overall application state, non-blocking multiplexed I/O (`poll`), and switches between discovery mode and gameplay matches.

- `discovery.c`/`discovery.h`: Manages LAN UDP peer broadcast announcements, dynamic rendering of the peer status table, and timestamp-based peer eviction.

- `challenge.c`/`challenge.h`: TCP listener configuration and two-way TCP match negotiation handshake (`initiate_challenge`, `handle_incoming_challenge`) with timeout controls.

- `challenge_udp.c`/`challenge_udp.h`: Datagram listener and handshake implementation for `--cost-cutting` mode using connected UDP sockets.

- `session.c`/`session.h`: High-level match turn execution (`play_as_mastermind`, `play_as_codebreaker`), terminal prompts, fair-play validation, and sequence revelation.

- `game.c`/`game.h`: Core board state management, out-of-order peg evaluation (`x`, `o`, `-`), guess input validation, and ANSI colour rendering.

- `transport.c`/`transport.h`: Abstracted transport layer providing unified `transport_send_all()` and `transport_recv_line()` functions across streaming TCP and custom reliable chunked UDP.

- `logger.c`/`logger.h`: Microsecond-resolution timestamped logging to `log.txt` with dynamic source/destination socket pair tracking and stream flushing.

- `terminal.c`/`terminal.h`: Non-canonical raw mode toggling, `tcflush` buffer draining, monotonic timing utilities, and signal handlers (`SIGINT`, `SIGTERM`) for terminal state recovery.

- `protocol.h`: Shared packet structures, magic identifiers, verbs, buffer dimensions and protocol constants.

#### Discovery

- Magic Identifier: 4-byte constant `"MMND"` (`MM_MAGIC`).

- Broadcast Payload Layout: Packed structure `struct mm_broadcast_pkt` containing:
    - `char magic[4]` (`"MMND"`).

    - `char player_name[32]` (null-terminated string).

    - `uint16_t listen_port` (stored in network byte order via `htons`).

- IP Resolution: Peer IP addresses are extracted directly from the incoming datagram packet metadata via `recvfrom()` source socket address (`struct sockaddr_in` and `inet_ntop`), never from the payload itself.

- Self/Loopback Packet Filtering: Broadcast datagrams looped back to the sending machine are filtered out by matching both the player name and the listener port (`strcmp(pkt.player_name, my_name) == 0 && peer_listen_port == my_listen_port`). Because each local instance binds to an ephemeral/unique listener port (`8000 + (getpid() % 1000)`), this allows multiple game instances running concurrently on separate terminals of the same machine to discover each other while ignoring their own broadcast echoes.

#### Message verbs

- `CHALLENGE\n` (`MSG_CHALLENGE`): Sent by the challenger to the opponent's listening port to propose a match.

- `ACCEPT\n` (`MSG_ACCEPT`): Sent back by the challenged player to agree to the game and establish match roles (Challenger = Mastermind, Acceptor = Codebreaker).

- `REJECT\n` (`MSG_REJECT`): Sent by the challenged player if declined or upon a 10-second prompt timeout.

- `<5-digit guess>\n`: Sent by the Codebreaker each turn containing their attempt (e.g. `12345\n`).

- `<5-char feedback>\n`: Sent by the Mastermind containing the peg ratings (`x`, `o`, `-`) evaluated for that round.

- `<5-digit secret>\n`: Sent by the Mastermind upon match completion (victory or round 12 exhaustion) to unmask the code to the Codebreaker.

#### Reliable transfer over UDP (`--cost-cutting`)

- Packet Structs:
    - `struct mm_data_pkt`: Contains `magic` (`"MMND"`), `pkt_type` (`PKT_TYPE_DATA`), `length`, `msg_id`, sequence number (`seq_num`), total chunk count (`total_chunks`), and fixed 4-byte payload `char payload[4]`.
    
    - `struct mm_ack_pkt`: Contains `magic`, `pkt_type` (`PKT_TYPE_ACK`), `msg_id`, and `ack_seq_num`.

- Sequence & Count Scheme: Messages are split into 4-byte slices indexed 0...N-1, with the total count embedded in `total_chunks` of every chunk packet.

- Transmission & Retransmission: Pipelined burst send (all N chunks sent immediately without waiting for intervening ACKs). Each chunk maintains an independent retransmission timer. If no ACK is received within 0.1 seconds, that individual chunk is retransmitted.

- Receiver & ACK Scheme: Receiver sends an immediate ACK packet for every received chunk referencing `seq_num` and `msg_id`. Chunks are placed into an indexed reassembly array - once all distinct chunks are collected, they are reconstructed in order.

#### Disconnection handling

- TCP: Detected when `recv()`/`read()` returns `0` (clean remote peer disconnect/FIN) or `< 0` with socket error (e.g. connection reset). Polls also check for `POLLHUP` and `POLLERR`.

- UDP:
    - Sender side: Declares peer disconnected if any chunk exceeds the retry threshold (50 retries x 0.1s = 5 seconds) without ACK.

    - Receiver side: Declares peer disconnected if 15 seconds elapse during an active mid-message chunk stream without completion, or 30 seconds elapse while waiting for a turn to start.

    - Both protocols print `<Player_name> disconnected. Press enter to go home.` and return safely to the discovery lobby.

#### Changed defaults

none

#### Assumptions

- Player names do not exceed 31 characters.

- The peer terminal supports standard ANSI 8-colour escape codes for coloured peg display.

- System clock monotonic timer (`CLOCK_MONOTONIC`) is available for sub-second interval arithmetic.

- Self/Loopback Packet Filtering: Broadcast datagrams from self are filtered using `(strcmp(pkt.player_name, my_name) == 0 && peer_listen_port == my_listen_port)`. It is assumed that two concurrent instances running locally on the same host bind to distinct listener ports (`8000 + (getpid() % 1000)`), and that two distinct remote players across a LAN will not simultaneously share both identical player names and identical listener port numbers.

#### Known bugs

none known

## xv6

### Build

```bash
cd xv6
make qemu     # boot xv6; Ctrl-A X to quit
make clean
```

### Run

```bash
# in the xv6 shell
cowtest
alarmtest
usertests -q

# or from outside
./test-xv6.py cowtest
./test-xv6.py alarmtest
./test-xv6.py -q usertests
```

### Copy-on-write fork

- Reference counts and locking: Physical page reference counts are tracked globally in `kernel/kalloc.c` using an integer array `ref_counts[PHYSTOP / PGSIZE]`. All reads and writes to `ref_counts` are protected by a dedicated spinlock `ref_lock` to prevent multiprocessor race conditions. When a page is initially allocated via `kalloc()`, its reference count is set to 1. When a page is shared across processes during `uvmcopy()`, `kaddref()` increments the count. In `kfree()`, the reference count is decremented; the page is only scrubbed and returned to `kmem.freelist` when its reference count drops to 0.

- PTE bit: Bit 8 (`1L << 8`) is defined as `PTE_COW` in `kernel.riscv.h`, utilising one of the two reserved software bits in the RISC-V paging specification.

- Page duplication:
    - When a process attempts to write to a CoW page, hardware generates a store page fault (`scause == 15`) handled in `kernel/trap.c`.

    - The handler verifies that `fault_va < p->sz` and that the corresponding page table entry contains `PTE_V`, `PTE_U`, and `PTE_COW`.

    - If valid, a new physical page is allocated using `kalloc()`, data is duplicated from the old physical page using `memmove()`, the PTE is remapped to the new page with `PTE_W` enabled and `PTE_COW` cleared, and `kfree()` is invoked on the old physical address to decrement its reference count.

    - In `kernel/vm.c`, `copyout()` performs this same duplicate-and-remap procedure whenever the kernel attempts to write into a user virtual address marked with `PTE_COW`, ensuring system calls do not overwrite shared pages.

### Alarms

- Fields added to `struct proc`:
    - `int alarm_interval`: Number of ticks between alarm invocations (0 disables the alarm).

    - `int ticks_elapsed`: CPU ticks accumulated since the last alarm or registration.

    - `uint64 handler_addr`: Virtual address of the user-space alarm handler function.

    - `int alarm_running`: Flag set to 1 when a handler is executing to prevent re-entrant calls.
    
    - `struct trapframe *alarm_tf`: Backup trapframe page allocated in `allocproc()` and freed in `freeproc()` (`kernel/proc.c`).

- State restoration: When the handler completes and invokes `sys_sigreturn()`, the kernel copies the saved register state from `p->alarm_tf` back into `p->trapframe` using `memmove()`. The function returns `p->trapframe->a0` so the syscall dispatcher in `kernel/syscall.c` preserves the restored `a0` return register rather than clobbering it.

- Re-entrancy protection: In `kernel/trap.c`, upon receiving a timer interrupt (`which_dev == 2`), the kernel checks that `p->alarm_interval > 0` and `p->alarm_running == 0`. When `p->ticks_elapsed` reaches `p->alarm_interval`, the trapframe is backed up, `p->alarm_running` is set to 1, and `p->trapframe->epc` is redirected to `p->handler_addr`. Subsequent timer ticks will not re-trigger the alarm until `sys_sigreturn()` clears `p->alarm_running` back to 0.

### Assumptions

- Physical memory allocations remain bounded within `PHYSTOP`.

- User virtual memory address passed into `sigalarm` and page fault handlers do not exceed `MAXVA`.

### Known bugs

none known
