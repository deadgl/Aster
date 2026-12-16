# Aster 0.1-1e63076 · validação

Os testes de compilação e do guest abaixo foram feitos em ambiente de desenvolvimento ou no GitHub Actions. A seção de diagnóstico físico registra separadamente os ensaios que o operador executou no aparelho.

## Diagnóstico físico no SM-S928B

O diagnóstico do aplicativo abriu sem root. O utilitário ARM64 da versão 0.1-1e63076 passou na verificação de SHA-256 e, em sessão privilegiada separada, enumerou o painel DSI, os modos de tela, as entradas, o brilho e a bateria. Os botões de volume apareceram em dispositivos diferentes. Ao pressionar ambos, o supervisor encerrou o processo de teste. Em outro ensaio, um processo filho criou um namespace de montagem privado e terminou com o namespace do pai preservado.

### Ensaios posteriores de tela e toque

Com o [utilitário de 2ab1da9](https://github.com/deadgl/Aster/tree/2ab1da9/oneos), duas entradas anunciaram os mesmos limites e dez posições de toque cada. A única entrada marcada como direta respondeu aos dois toques. O controlador DSI estava configurado para 720 × 1560 a 60 Hz. O modo preferido anunciado era 1440 × 3120 a 120 Hz. Esses valores descrevem uma execução e podem mudar.

O [teste fora da tela](../oneos/README.md#display-and-input-trials) conferiu os pixels de um buffer RGBA de 64 × 64 após transporte local sem root. O driver anunciou importação PRIME, buffers simples e modificadores. A importação do buffer do guest e a exibição no painel ainda precisam de validação.

A One UI permaneceu ativa em todos os ensaios. O teste dos botões foi feito em uma execução separada. A recuperação real da tela após uma falha segue sem teste. A seleção automática de entrada, o mapeamento para cinco contatos do guest e o ajuste de escala foram testados com dados simulados.

## Identidade do pacote

| Item | Valor |
| --- | --- |
| Fonte compilada | [1e6307694c9e90eabef4671919c7b408aeb722ec](https://github.com/deadgl/Aster/tree/1e6307694c9e90eabef4671919c7b408aeb722ec) |
| Base upstream | [tiann/iDroid a43e7b6](https://github.com/tiann/iDroid/commit/a43e7b61d5d9887d4adc6b1aa4fcf0483c2f82da) |
| APK | [Aster-arm64 no GitHub Actions](https://github.com/deadgl/Aster/actions/runs/49702797710/artifacts/16956506245), `io.github.deadgl.aster`, código `10778`, ARM64 |
| SHA-256 do APK | `d0d78c354dd7b1400688c395fbef18570df707e3006b47fcffc938e5cc4c151c` |
| SHA-256 do certificado | `005418fea039fa76d305f9bee00d0a3cd62eb638dddeee22cef8e08bac5e77b7` |
| SHA-256 de aster-probe | `07b157d7c2b52c9a0b225b9e89d5f9c624cace09c2df981d71b3eb35a4456639` |

A assinatura v2 e v3 foi conferida novamente depois de baixar o arquivo do Actions. O certificado corresponde ao da compilação local. Cada compilação pode produzir bytes diferentes. Para atualizar o aplicativo, mantenha a mesma chave privada e use um código de versão maior.

O último commit do upstream incorporado ao histórico da main foi [c817136](https://github.com/tiann/iDroid/commit/c81713642c46ec04802ed4d4d92f29d700ec1a87). Ele corrige apenas sete textos obsoletos em turco e a ligação do teste isolado de kevent. As duas correções já estavam presentes no Aster compilado. A integração preservou a variante mais estrita do teste do Aster. Os arquivos de execução permanecem idênticos aos de 1e63076.

## O que passou

| Verificação | Resultado e alcance |
| --- | --- |
| [Build ARM64](https://github.com/deadgl/Aster/actions/runs/49702797710) | Xcode 27.2, helpers do guest, Metal, Vulkan, Turnip, ikernel, fwprep, Aster e os componentes nativos do OneOS. O APK inclui apenas o diagnóstico do OneOS. |
| [Arquivo oficial do Procursus](https://github.com/deadgl/Aster/actions/runs/49702797699) | SHA-256, extração, atributos, fila, registro do launchd, volta ao perfil original e remoção em uma árvore descartável. |
| [Regressões do host](https://github.com/deadgl/Aster/actions/runs/49702797729) | Verificação dos módulos Go, testes Java, 135 testes de scripts em Node, 7 testes de tradução e 12 de ferramentas de desempenho. O teste isolado de kevent voltou a compilar e passou no ARM64. |
| [Guest de iPhone em ARM64](https://github.com/deadgl/Aster/actions/runs/49702797729) | 58 testes de guest, prévia de papel de parede e 27 comparações de ABI concluídos. O conjunto de referência do upstream admite 14 diferenças conhecidas em cinco dessas comparações. Nenhuma diferença fora das previstas falhou neste teste. |
| Rootful | Inicialização do shell de teste, `dpkg --print-architecture` com resultado `iphoneos-arm` e `apt-get --version` com APT 2.9.4. A cópia foi desativada, retomada e excluída. |
| Rootless | A classe do APK extraiu o arquivo real em pasta temporária, com Sileo 2.5.1, dpkg e APT. O teste verificou os executáveis, a arquitetura `iphoneos-arm64` e a preservação de remoções em novas ativações. |
| Recuperação | Testes da seleção de serviços no boot seguro. Um teste local isolou os trechos de decisão do kernel e simulou duas falhas precoces do SpringBoard, incluindo a geração do aviso. |
| Diagnóstico e supervisor | 79 verificações dos utilitários DRM, validação de bloqueios individuais, sequência dos botões e sete cenários do processo nativo. O leitor de relatórios foi testado com dados sintéticos em português e inglês. |

## Injeção e Safe Mode

O [ensaio independente](https://github.com/deadgl/Aster/actions/runs/49704098071) passou nos 14 cenários. O Xcode compilou um aplicativo próprio e uma biblioteca inerte que sinaliza seu carregamento. No runner ARM64, o ikernel executou o aplicativo dentro do iOS 27.2.1 descartável. A verificação usou a saída do processo filho. Marcar uma opção nas configurações não seria evidência suficiente de que a biblioteca foi carregada.

| Cenário por perfil | Rootful | Rootless |
| --- | --- | --- |
| Sem carregador | Ausente | Ausente |
| Carregador presente, sem módulo | Ausente | Ausente |
| Opção de injeção desligada | Ausente | Ausente |
| Nenhum perfil habilitado | Ausente | Ausente |
| Aplicativo solicitando Safe Mode | Ausente | Ausente |
| Perfil correto, carregador, módulo e injeção habilitados | **Carregada** | **Carregada** |
| Somente o outro perfil habilitado | Ausente | Ausente |

O [código do ensaio](https://github.com/deadgl/Aster/tree/fc87d86aacacf2d7653c13064d39ada972121f63/tests/aster) e seu [workflow](https://github.com/deadgl/Aster/blob/fc87d86aacacf2d7653c13064d39ada972121f63/.github/workflows/aster-selftest.yml) ficam no branch separado `aster-ci`. O aplicativo e a biblioteca de teste não fazem parte do APK. Esse ensaio comprova o carregamento da biblioteca pelo caminho compatível com TweakInject no aplicativo controlado. Ele não testa hooks do ElleKit, código de terceiros ou o SpringBoard real.

## Regressões

A versão anterior teve uma falha de ligação no teste isolado do coletor de eventos após uma atualização do upstream. O teste passou a declarar expressamente que não possui descritores ICMP e abortaria se tomasse esse caminho. O código de rede de produção permaneceu intacto. Tanto a compilação quanto a execução de `keventservicetest` passaram na versão entregue.

O benchmark avaliou seis operações básicas, com dez execuções de cada uma. A variação da mediana ficou entre −1,8% e +0,9% em relação ao commit anterior do Aster. Esse intervalo não mede o desempenho gráfico, o custo de tweaks ou a autonomia no Galaxy. As diferenças de ABI já catalogadas pelo upstream apareceram em `memory_entry_ownership` (2), `semaphore` (1), `setattrlist` (6), `sockopt` (3) e `vmcopy_eof` (2).

## O que falta verificar

- **App Mode** — coexistência com os outros APKs, boot na Adreno 750, câmera, áudio, rede, temperatura e estabilidade de quadros, inclusive em QHD+.
- **Arquivos** — permissões persistentes de pasta e integração com o app Arquivos. A pasta Android compartilhada é somente para leitura no iOS. Os fluxos de envio nos dois sentidos são separados.
- **Pacotes** — execução do serviço de inicialização em uma sessão gráfica, atualização dos repositórios, resolução de dependências e uso real de Sileo, Zebra e MTerminal. O teste da versão do APT não cobre uma transação de instalação.
- **Tweaks** — o APK não acompanha ElleKit. Não foram validados Flex 3, FLEXing, PrisonFLEX ou Filza, nem a recuperação de um crash causado por um pacote real. Aster não altera a arquitetura desses pacotes.
- **Direct KMS** — bloqueado mesmo com root. Faltam a integração ativa ao guest, a transição de serviços Android, a comprovação de buffers e áudio compatíveis e a restauração da One UI. O teste de volume encerra só um processo de ensaio.

Os arquivos da Apple usados pelo runner ficam no armazenamento temporário da execução. Os artifacts contêm apenas o que os workflows de compilação e teste especificam. Veja [instalação e recuperação](Instalacao-PT-BR.md) e [créditos](../CREDITS-ASTER.md).
