# 08 · Two threads, one memory block

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/08-shared-memory.md)

## How do we return data without copying the block?

One thread prepares a block of samples and another should process them in
place. Passing an address tells the recipient **where** the data lives.
A **grant** establishes **who** may access it and with which permissions.
We still have to agree on **when** each participant may write.

In this lab only the first word of a block changes. That lets us follow the
whole protocol with two easy-to-distinguish values. The block carries the
data and two notification bits mark the handoffs.

![The owner grants read and write access, signals the start and receives confirmation after the same block changes](../../assets/diagrams/08-shared-memory.en.png)

[Draw.io source](../../assets/diagrams/08-shared-memory.en.drawio)

## Experiment: verify the write from both sides

From the root of `ulmk`, run the SDK case in single-CPU RISC-V QEMU:

```sh
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --test sdk_suite/mem_grant
```

Look for `.ok grant`, `.ok peer_read`, `.ok peer_wrote` and `.ok owner_sees`.
At the end expect `.ok unmap`, `mem_grant: pass=11 fail=0` and `mem_grant: PASS`.
A successful grant alone wouldn't show that the owner could see the write.

![mem_grant console checking the read, write and owner's observation](../../assets/animations/08-shared-memory.gif)

[Transcript](../../assets/animations/08-shared-memory.txt) · Recorded excerpt with edited pauses.

## Follow the first word

In `tests/sdk_suite/mem_grant/root_thread.c`, read `ulmk_root_thread` and
`peer_entry` side by side:

| Stage | Owner | Peer |
|---|---|---|
| Setup | Maps 256 bytes, writes `0xC0FFEE` and publishes `g_shared` | Created with `ULMK_CAP_NONE`, without inheriting the area |
| Handoff | Grants read and write access and signals `0x1` | Waits for `0x1` before reading |
| Processing | Waits for `0x2` | Checks `0xC0FFEE`, writes `0xBEEF` and signals `0x2` |
| Return | Checks `page[0] == MAGIC_PEER` | Exits |

The test also requires grants to fail with a null address or a recipient
that has already been terminated. That's why `.ok grant_dead` represents
a refusal. The owner then unmaps the block. `volatile` in the code doesn't
provide mutual exclusion: the protocol separates the turns.

## Exercise: which check is indispensable?

**Hypothesis.** If the peer changed a private copy, it could report a write
without changing the original block.

**Procedure.** On paper, make one column for `page[0]` and another for the
copy. Start both at `MAGIC_OWNER`. Change only the copy, set `g_peer_wrote`
and trace the three `CHECK` calls after the wait for `0x2`.

**Check.** `peer_read` and `peer_wrote` could pass; `owner_sees` would
fail. Compare with the recording. To examine the effect of withdrawing
access, revisit scenario 3 of [isolation](04-isolation.md).

See the [memory API](../../api_spec.md) and the
[developer guide](../developer-guide/index.md).
Next: [09 · SMP](09-smp.md).
