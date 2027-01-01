# O que o teste de isolamento do TriCore no QEMU comprova

[![Read this documentation in English](../../../../docs/assets/icons/en.svg)](TRAP_LIMITATIONS.md)

<!-- doc:reference -->

[Portabilidade](../../../../docs/pt-BR/porting/index.md) · [Perfil TC397B](README.pt-BR.md) · [API de arquitetura](../../../../docs/arch_api_spec.pt-BR.md)

`mem_isolation: PASS` significa que as verificações habilitadas passaram.
Isso **não** comprova que uma thread de usuário teve seu acesso ao kernel
negado. Leia primeiro as linhas de cada cenário no
[caso do SDK](../../../../tests/sdk_suite/mem_isolation/root_thread.c).
A condição de exclusão verifica as macros do compilador para TriCore,
não a versão do QEMU.

| Cenário atual | Build TriCore | O que o cenário verifica |
|---|---|---|
| 1. Mapeamento anônimo | Executa | O chamador consegue usar o mapeamento. |
| 2. Leitura por grant | Executa | O destinatário consegue ler o bloco concedido. |
| 3. Desmapeamento e revogação | `SKIP` | Perda do acesso herdado quando o dono libera o bloco. |
| 4. Execução de código do kernel | `SKIP` | Bloqueio da busca de instrução pelo usuário. |
| 5. Leitura de dados do kernel | `SKIP` | Bloqueio da leitura de dados. |
| 6. Sem área herdada | `SKIP` | Bloqueio do acesso ao bloco da thread mãe. |
| 7. Leitura de um TCB | `SKIP` | Bloqueio da leitura pelo handle da thread. |

Há duas limitações distintas. Nos cenários 3, 6 e 7, o próprio mapa cobre o
pool. Nos cenários 4 e 5, o mapa exclui o acesso, mas a versão investigada
do emulador nem sempre o revalidava. Aumentar o número de slots não resolve
ambos os problemas.

## O que o porte programa hoje

Em [arch.c](../../arch.c), `mpu_user_static()` e `ulmk_arch_mpu_switch()`
dividem as quatro faixas de dados da seguinte forma:

| Faixa | Finalidade |
|---|---|
| DPR0 | Acesso privilegiado a dados, conjunto de proteção PRS 0. |
| DPR1 | Leitura e escrita em PRS 1 da RAM de usuário até o fim do pool, incluindo `USER_HEAP` quando contíguo. |
| DPR2 | Leitura em PRS 1 da flash usada na linkedição, sem incluir o console ou todo o MMIO. |
| DPR3 | Um mapeamento físico, instalado antecipadamente porque `DEADD` não é confiável. |

As faixas de código são independentes. PRS 1 pode executar código de usuário
(CPR1), mas não do kernel (CPR0). PRS 0 pode executar ambos. `PSW.PRS[13:12]`
seleciona o conjunto; `DPRE` e `DPWE` controlam dados e `CPXE` controla a
execução. O porte atual escreve `CPXE` em `0xE000 + 4 * prs`. Notas antigas
chamavam esse endereço de `CPRE`. Não há um segundo banco de habilitação de
código em `0xE040`; esse endereço pertence a Safety RGNLA no TC27x. Não
duplique a escrita.

## Como ler o registro histórico

Em 05/07/2026, o antigo `tests/memory_isolation_integ` rodou no Linumiz
`release/ifx/tricore-2.0` (v10.2.94). Os cenários 1 e 2 passaram. O antigo
cenário 3 era uma **escrita entre threads**, diferente da revogação atual.
Ele e os cenários 4 e 5 registraram `PARTIAL`: a sondagem chegou ao valor
de progresso 2 em vez de terminar em um trap.

A desmontagem confirmou um `calli` para `ulmk_arch_cpu_irq_save` em
`0x80002400` naquela imagem. A chamada deveria provocar MPX. Uma leitura de
`_ulmk_kernel_data_start` em `0x70000000` deveria provocar MPR. Esses
endereços identificam aquele ELF e não são entradas fixas do teste.

O log de `-d mmu` mostrou estas entradas representativas, as duas primeiras
no boot e as últimas em PRS 1:

```text
tricore_cpu_tlb_fill address=0x70000000 ... prot 7
tricore_cpu_tlb_fill address=0x80004012 ... prot 7
tricore_cpu_tlb_fill address=0x7003bfc0 ... prot 3
tricore_cpu_tlb_fill address=0xbf000020 ... prot 3
```

`prot 7` significa RWX e `prot 3`, RW. Não apareceram entradas
`TLBRET_MPX` ou `TLBRET_MPR` referentes aos acessos proibidos. Um primeiro
acesso podia executar `tricore_mpu_check()` em `helper.c` (varredura de 16
faixas naquele modelo) e encaminhar uma negação para um trap de proteção.
Já uma tradução em cache desde PRS 0 podia conservar RWX. A investigação
atribuiu o comportamento à falta de invalidação na troca de PRS e nas
escritas dos registradores de habilitação naquele fork, inclusive no caminho
de `gen_mtcr`. O tamanho da varredura não indica quantas faixas a placa configura.

## Como reavaliar outra versão do emulador

Registre a revisão exata e os limites das seções do ELF. Compare acessos
novos e já presentes no cache com o rastreamento da MMU; verifique a
invalidação no `RFE` e nas escritas de `MTCR` em DPRE, DPWE e CPXE. Confirme
que um acesso negado ao usuário passa pelo [vetor de proteção](../../vectors.S)
e encerra a thread responsável. Não use `SKIP` como evidência nem extrapole
o registro histórico para outra versão. Use a suíte em hardware do TC275,
incluindo `silicon_mem_grant` para o pool, para verificar a proteção no silício.
