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

The owner maps the block, writes the first word and grants the peer both
read and write access. The grant is the peer's only way in:

<!-- example: tests/sdk_suite/mem_grant/root_thread.c#lend-page -->
```c
	page[0] = MAGIC_OWNER;
	g_shared = page;

	/* No inherited areas: the grant is the peer's only way in. */
	peer = sdk_spawn("peer", peer_entry, NULL, 10u, 1024u, ULMK_CAP_NONE);
	CHECK("peer", peer != ULMK_TID_INVALID);
	rc = ulmk_mem_grant((void *)page, 256u, peer,
			    ULMK_PERM_READ | ULMK_PERM_WRITE);
	CHECK("grant", rc == ULMK_OK);

	ulmk_notif_signal(g_done, 0x1u);
	bits = 0u;
	ulmk_notif_wait(g_done, 0x2u, &bits);
	CHECK("peer_read", g_peer_read_ok);
	CHECK("peer_wrote", g_peer_wrote);
	CHECK("owner_sees", page[0] == MAGIC_PEER);
```

The peer waits for the handoff bit, checks the owner's pattern, overwrites
the same word and signals completion:

<!-- example: tests/sdk_suite/mem_grant/root_thread.c#peer-write -->
```c
static void peer_entry(void *arg)
{
	uint32_t bits = 0u;

	(void)arg;
	ulmk_notif_wait(g_done, 0x1u, &bits);
	if (g_shared) {
		g_peer_saw = g_shared[0];
		g_peer_read_ok = (g_peer_saw == MAGIC_OWNER);
		g_shared[0] = MAGIC_PEER;
		g_peer_wrote = 1;
	}
	ulmk_notif_signal(g_done, 0x2u);
	ulmk_thread_exit();
}
```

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
