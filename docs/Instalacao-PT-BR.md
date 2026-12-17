# Aster no Galaxy S24 Ultra

**Comece pelo App Mode.** O APK é independente do iDroid e do SukiDroid. O Android identifica o Aster como `io.github.deadgl.aster`. O menu começa em inglês. O idioma do iOS pode seguir o do Android. O Aster não pede root do Android para rodar o guest.

## Instalar ou atualizar

1. Abra [Releases](https://github.com/deadgl/Aster/releases). Baixe `Aster-arm64.apk` e `SHA256SUMS` na mesma pré-release. Prefira **Beta**. Uma **Alpha** pode ter testes pendentes ou com falhas. Confira os resultados nas notas da versão. A ferramenta avulsa de diagnóstico continua no artifact **Aster-arm64** do [Actions](https://github.com/deadgl/Aster/actions/workflows/apk.yml).
2. Compare o hash do APK com o de `SHA256SUMS`. No Windows, use `Get-FileHash .\Aster-arm64.apk`. No Termux, use `sha256sum -c SHA256SUMS` na pasta extraída. A impressão digital do certificado fica em [aster-cert.sha256](../scripts/aster-cert.sha256).
3. Abra o APK. Se o Android pedir, permita a instalação pelo gerenciador de arquivos escolhido. Revogue essa permissão ao terminar. Para atualizar, instale por cima da versão anterior. Se aparecer conflito de assinatura, confira o certificado antes de fazer qualquer alteração. Desinstalar ou limpar os dados do Aster apaga os perfis.
4. Abra **Aster**, selecione **iPhone** e siga as verificações iniciais. A base usa iOS 27.2.1, modelo iPhone 14. O assistente obtém os componentes necessários dos servidores da Apple. Respeite a licença aplicável. Reserve cerca de 50 GB livres para a preparação inicial e espaço extra para uma segunda cópia do sistema e dos dados se usar rootful.
5. Mantenha o Aster aberto e a tela ligada durante o primeiro boot. Antes de instalar pacotes, confira a tela inicial, o toque, o som e a rede. Abra as configurações do Android do Aster pelo atalho **Settings**, mantendo o ícone do Aster pressionado na tela inicial.

### Próximas atualizações pelo app

Se o seu botão **Download** ainda abre o navegador, instale uma vez o APK da nova pré-release por cima da versão atual. Ative **Settings → Beta builds** para receber Betas. As Alphas e o KMS Lab continuam disponíveis separadamente no GitHub.

**Se a versão instalada for 10814 (0.1-e5cec40), use Install para atualizar.** O Android 16 rejeita um argumento extra do instalador com root dessa versão. O download verificado continua disponível para o instalador normal.

1. No aviso inicial ou em **Settings → Check for updates**, toque em **Download**. Acompanhe o progresso no Aster. Você pode cancelar ou tentar de novo. **Release page** continua abrindo a página da versão.
2. Aguarde **Ready to install**. O Aster confere tamanho, SHA-256, nome do pacote, versão mais nova e certificado de assinatura. Salve o trabalho no sistema convidado. Aguarde o fim de instalações, da preparação do firmware e de operações nos perfis.
3. **Install** abre o instalador do Android. Se o Android pedir, autorize o Aster como fonte de instalação e volte ao app. Confirme a atualização no sistema. Você pode revogar essa autorização depois.
4. **Install with root** é opcional. Ao confirmar, o Aster encerra os convidados antes de chamar o gerenciador de root, mesmo se o pedido for negado. O Android usa o mesmo UID para o Aster e seus convidados. Prefira uma autorização de uso único e revogue qualquer autorização salva antes de abrir o convidado novamente. Se o gerenciador só oferecer permissão permanente, prefira **Install**.

Se o root estiver indisponível ou for negado, volte a **Install** sem baixar novamente. Se a instalação exceder 90 segundos, confira a versão instalada antes de repetir. O Android pode já ter recebido o APK. A atualização não executa comandos de KMS nem reinicia o aparelho.

## Ajustar a tela e a GPU

Comece com **GPU Renderer → Auto** e a resolução padrão. Se a tela estiver em QHD+ com proporção 1440 × 3120, **Display → Interface size → 480 pt** e **Rendering quality → 3×** solicitam esse tamanho no guest. A opção **Pixel-perfect display** centraliza a imagem quando ela cabe. Uma escala menor reduz o uso de memória e GPU.

Use **Refresh rate** para escolher Auto, 30, 60, 90 ou 120 Hz. O Android pode limitar a frequência. A taxa solicitada não garante o mesmo número de quadros por segundo. O driver do sistema e o Mesa Turnip precisam passar na verificação de GPU. Nunca desative as proteções térmicas.

## Conectar a pasta do Android

1. Crie uma pasta de teste com um arquivo simples e sem dados pessoais.
2. Em **Shared Folder → Aster Assistant**, instale ou atualize o assistente no iOS. Em **Shared Android folder → Choose folder**, selecione apenas a pasta de teste.
3. No iOS, abra o Aster e toque em **Connect or refresh Android folder**. Em **Files → Browse → … → Edit**, ative a localização Aster. A extensão também pode aparecer como Android.
4. Abra o arquivo no iOS. Altere-o no Android e atualize a conexão no assistente. Para encerrar o acesso, use **Stop sharing** no Android.

O acesso à pasta é somente para leitura no iOS. Arquivos já copiados para o guest continuam lá. A autorização da pasta é uma configuração do aplicativo e pode valer para os dois perfis do iPhone. Nunca compartilhe a pasta que contém a chave de assinatura.

### Enviar arquivos em cada direção

Abra o app Arquivos dentro do iOS uma vez. O Aster também preserva estas opções do upstream.

- **Android para iOS** — compartilhe um arquivo com **Send to iOS**. Procure em **On My iPhone → From Android**.
- **iOS para Android** — salve uma cópia em **On My iPhone → Send to Android**. Quando o Aster concluir a transferência para `Download/iOS`, ele remove o item da pasta de envio se o arquivo não mudou durante a cópia.
- **Arquivos do guest no Android** — o seletor de documentos do Android pode abrir a localização **On My iPhone**. Feche editores de arquivos antes de trocar de perfil e revise o que estiver aberto. A localização acompanha o perfil ativo.

## Preparar o perfil rootful

Se quiser testar os dois modos, **crie primeiro o rootful** em um iPhone sem rootless. A cópia contém o sistema inteiro, inclusive dados do iPhone naquele momento. As mudanças nos perfis seguem separadas.

1. Salve o trabalho no guest. Entre em **Jailbreak → Create rootful profile**. Escolha **APT + DPKG**, um dos gerenciadores, **MTerminal** ou **Sileo + Zebra + MTerminal**.
2. Escolha uma senha exclusiva do terminal do guest, com pelo menos oito caracteres. A senha fica na fila privada do perfil até o guest aplicá-la. Use uma senha diferente das suas contas.
3. Aguarde a cópia e a preparação do Procursus 1700. Aster verifica o SHA-256 do arquivo antes de instalar. Se a cópia ou a troca atômica falhar, o aplicativo preserva o sistema anterior. A operação pode levar vários minutos.
4. Abra o Aster normalmente. O serviço do launchd executa a preparação e tenta instalar a fila. Em **Logs**, confira **Profile operation log** para a cópia e **Rootful startup log** para os resultados dentro do iOS. **Queue packages** mostra os itens pendentes.
5. Se o terminal estiver instalado, verifique `dpkg --print-architecture`, `dpkg --audit` e `apt-get check` dentro do iOS. Um aplicativo aparecer na tela inicial não comprova que todas as dependências funcionam.

**Restore original profile** estaciona a cópia rootful e recupera o sistema original. **Resume rootful profile** volta à cópia com injeção desligada. **Delete offline rootful profile** apaga definitivamente a cópia rootful e seus dados. Só use essa ação depois de exportar o que precisa guardar.

## Alternar para rootless

No sistema original restaurado, habilite **Jailbreak → Sileo and rootless bootstrap** e reinicie o guest. O ambiente rootless usa Procursus 1900 em `/var/jb`. Também é possível usar o guest iPad separadamente. Desligue a opção antes de retomar o rootful. O desligamento mantém os pacotes. Se instalar o rootless primeiro, o Aster recusa criar um rootful a partir desse sistema para evitar misturar os dois.

## Tweak Injection e recuperação

O acesso rootful, o gerenciador de pacotes e a injeção são verificações independentes. Inicialmente, deixe **Tweak Injection** desligado. Aster procura um carregador compatível com TweakInject ou ElleKit no perfil ativo. Não há carregador incluído. O aviso de arquivo detectado apenas indica que ele está presente.

| Ambiente | Arquitetura do pacote |
| --- | --- |
| Rootful Procursus 1700 | `iphoneos-arm` |
| Rootless Procursus 1900 | `iphoneos-arm64` |

Confira a versão do iOS, a arquitetura, as dependências e a origem do pacote. Não force a instalação. Flex 3, FLEXing, PrisonFLEX e Filza ainda precisam de validação individual no iOS 27. Se houver um problema, desative a injeção nas configurações do Android. Abra **Recovery → Start in safe mode** para um boot de diagnóstico do iPhone com renderização por CPU. Remova o último pacote suspeito quando o gerenciador estiver disponível ou volte ao perfil original.

Após duas falhas precoces do SpringBoard em condições previstas, o kernel tenta reiniciá-lo sem a injeção gerenciada. Esse mecanismo não cobre todo tipo de travamento e não desfaz alterações nos arquivos do guest.

## Diagnóstico do S24 Ultra

Use **Hardware Diagnostics → Inspect hardware**. A entrada **Execution Mode → Direct KMS Mode** também abre esse diagnóstico. Se aparecer `Permission denied`, mantenha as proteções do Android ativas. O [guia do diagnóstico independente](../oneos/README.md) explica o teste opcional dos botões e a verificação do namespace privado.

Para analisar o relatório no celular ou no PC, salve a saída de `./aster-probe > aster-hardware.txt`, abra [Aster-Inspect.html](../site/diagnostics/Aster-Inspect.html) localmente, escolha **Português → Abrir arquivo** e selecione o TXT. O leitor funciona sem internet. Ele mostra quais dados o Android forneceu e deixa como pendente tudo o que a leitura não confirmou.

O modo direto está bloqueado. Os componentes nativos foram adaptados para descobrir recursos em tempo de execução. Ainda faltam a transferência da tela, a conexão completa ao guest e a restauração comprovada da One UI. O ensaio dos dois botões só interrompe um processo de teste. Nenhuma dessas etapas exige desbloquear o bootloader ou alterar as partições do aparelho.

## O que registrar no primeiro teste físico

Anote o commit, o modo de tela e o driver usado. Confira primeiro o boot limpo, depois a pasta compartilhada e o perfil rootful. Teste a restauração antes de acrescentar o rootless. Guarde o resultado de cada etapa separadamente. Para compartilhar logs, remova nomes pessoais, identificadores, endereços de rede, caminhos privados e senhas. Nunca envie o arquivo da chave de assinatura.

Consulte também o [relatório de validação](Aster-validation.md) com os resultados e as limitações desta versão.
