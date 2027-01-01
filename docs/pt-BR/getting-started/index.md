# A primeira mensagem da aplicação

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/getting-started/index.md)

Você vai compilar um firmware completo, iniciar uma placa simulada e localizar
a thread que imprime a mensagem. Não é preciso ter uma placa física nem os
outros repositórios.

## 1. Prepare o ambiente

Este roteiro usa Linux em um computador x86-64. Instale **Git**, **Python 3.9
ou mais recente** e o [Docker Engine](https://docs.docker.com/engine/install/).
No Ubuntu 22.04 ou 24.04, por exemplo, `sudo apt install git python3` instala
os dois primeiros. Para o Docker, siga as instruções da sua distribuição.

Execute os comandos deste guia no terminal do seu computador, **fora do
contêiner**. Antes de continuar, confira o ambiente com seu usuário habitual:

```bash
git --version
python3 --version
docker info
```

Os dois primeiros comandos mostram as versões instaladas. O último precisa
mostrar a seção `Server` sem erros. Se aparecer `permission denied`, confira
as [permissões de acesso ao Docker](https://docs.docker.com/engine/install/linux-postinstall/).

## 2. Obtenha o ulmk

Se já tem o código, abra a pasta `ulmk/`, onde fica `tools/`. Caso contrário,
com sua chave SSH configurada no GitHub, execute:

```bash
git clone git@github.com:uLipe/ulmk_microkernel.git ulmk
cd ulmk
```

O script `dev.py` prepara o ambiente de compilação
automaticamente. No primeiro uso, ele precisa de internet e pode levar de
20 a 30 minutos para montar a imagem Docker. Depois, reutiliza essa imagem.
O contêiner já traz CMake, Ninja, os compiladores e o simulador QEMU. Você
não precisa instalar essas ferramentas no computador nem abrir o contêiner
manualmente.

## 3. Compile e execute para a mesma placa

```bash
python3 tools/dev.py build --board boards/qemu_riscv_virt --clean \
    --no-components --component hello_world
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt
```

O primeiro comando compila apenas o exemplo `hello_world` com o kernel e o
suporte da placa virtual. Quando aparecer `Build OK`, o firmware estará em
`../build/ulipe-riscv-qemu_riscv_virt/ulmk` no seu computador, fora da pasta
do repositório. O segundo comando executa esse arquivo no QEMU. Confira se
o campo `Board` do banner mostra `qemu_riscv_virt`. Depois, procure
estas três linhas entre as mensagens seguintes:

```text
ulmk: kernel entry
ulmk: switching to root thread
ulmk: hello from userspace — hello world!
```

![Console: início do kernel, entrada na root thread e mensagem da aplicação](../../assets/animations/first-run.gif)

[Versão em texto](../../assets/animations/first-run.txt) · Trecho com pausas editadas, sem valor de medição.

## 4. Descubra quem imprimiu a última linha

A thread inicial (root) inicia os serviços da placa e cria a thread que
imprime a mensagem. Nesta placa, `ULMK_CONFIG_SIM_EXIT` está habilitado:

<!-- example: components/hello_world/src/root_thread.c#boot-hello -->
```c
void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	board_services_init(info);
	hello_world_init(info);
#if ULMK_CONFIG_SIM_EXIT
	hello_world_wait();
	ulmk_board_sim_exit(0);
#endif
	ulmk_thread_exit();
}
```

A root espera um sinal de conclusão antes de encerrar o simulador com código
de saída 0. Quem imprime é `hello_entry`, que sinaliza a conclusão **depois**
da chamada ao console. Em `components/hello_world/src/hello_world.c`, troque
`hello world!` pelo seu nome em `board_console_puts()`. Repita **os dois comandos
da etapa 3**: `build qemu` sozinho reutiliza o executável anterior. Das três
linhas acima, só a última deve mudar.

## Se o resultado for diferente

- **O Docker não conecta:** confira `docker info` na máquina anfitriã antes de alterar o firmware.
- **A saudação não aparece:** veja se a compilação terminou sem erros e se os dois comandos usam a mesma placa. Uma imagem só com o kernel não imprime a saudação.
- **O simulador não encerra:** neste exemplo, isso indica um problema. Interrompa com Ctrl+C e compare a última mensagem com as três etapas acima.

Continue pelas [aulas práticas](../learn/index.md) ou [crie seu próprio componente](../user-guide/index.md).
Para trocar de placa ou entender como o firmware é gerado, consulte o
[sistema de compilação](../../build_system_spec.pt-BR.md).

## Referência

- Build: [dev.py](../../../tools/dev.py)
- Espaço de usuário: [hello_world.c](../../../components/hello_world/src/hello_world.c) · [root_thread.c](../../../components/hello_world/src/root_thread.c)

---

[ulmk](../../../README.pt-BR.md) · [Referência](../reference/index.md) · [Glossário](../glossary/index.md)
