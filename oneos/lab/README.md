# Aster KMS Lab · hardware Alpha

[Public releases](https://github.com/deadgl/Aster/releases?q=kms-lab) · [Source](https://github.com/deadgl/Aster/tree/main/oneos/lab) · [GPL-3.0-or-later](../../LICENSE)

## Teste no Android

Instale apenas **Aster-KMS-Lab-arm64.apk** para o teste. O aplicativo é separado do Aster e funciona sem firmware do iOS. Requer ARM64, Android 13 ou posterior e uma sessão de root já disponível. O laboratório não instala root nem configura sua inicialização. Se perder o root temporário for inaceitável, não faça o teste de exibição. Uma falha do driver ou do kernel pode exigir reinicialização.

1. Mantenha a tela interna desbloqueada e o aparelho frio, com mais de 20% de bateria. Salve o trabalho aberto. Inicie **Aster KMS Lab** pelo ícone ou por **Aster → Settings → Hardware Diagnostics → Aster KMS Lab**. Não conceda root ao Aster principal.
2. Toque em **Check device with root**. Se o gerenciador permitir, dê acesso temporário apenas ao **Aster KMS Lab**. O laboratório consulta a rota DSI atual, o controlador, os ciclos de atualização, os planos e os botões. Ele cria um framebuffer próprio e pede ao driver a validação atômica sem exibi-lo.
3. Se aparecer **Test blocked** ou **Root verified · DRM access denied**, pare e use **Copy local report**. Root não garante a posse do DRM. A One UI pode já ter esse controle. Não pare serviços, não altere o SELinux e não tente forçar o teste.
4. Se aparecer **Driver check passed**, o botão **Test real KMS · 3 seconds** fica disponível por até um minuto. Leia o aviso e confirme se quiser prosseguir. O laboratório repete a verificação. Espere a instrução, solte os botões, segure os dois volumes por 1,5 segundo e solte. O Android também pode alterar o volume.
5. Procure uma faixa central com seis cores. A faixa deve desaparecer sozinha após três segundos. Para terminar antes, pressione os dois volumes novamente ou toque em **Stop test**. Ao sair do aplicativo, ele também solicita a retirada da faixa. Não use o botão de energia na combinação.
6. Copie o relatório e anote se viu as cores e se a imagem normal retornou. O relatório é local. Revise o texto antes de compartilhar e remova a permissão de root do laboratório ao terminar. Se aparecer **Recovery unconfirmed**, não repita o teste.

### Entender o bloqueio

Se o driver recusar o `TEST_ONLY` com `EACCES` ou `EPERM`, o laboratório consulta `GET_LEASE` no mesmo descritor. Essa consulta só lê o conjunto de objetos autorizado. O laboratório mantém o teste de exibição bloqueado em todos os casos de recusa.

- Se as duas chamadas forem negadas, o laboratório procura uma confirmação independente na tabela de clientes do driver, apenas se ela já estiver acessível. A mensagem `another process reports master=y` confirma que o kernel indicou outro processo com controle. Sem essa informação, a identidade do controlador permanece desconhecida.
- Se a consulta listar conector, controlador e plano, a recusa da operação atômica exige investigação no driver. Uma lista incompleta indica que nem toda a rota escolhida consta na autorização.
- `Exit 5` indica que uma condição do teste falhou antes da alteração de tela. O laboratório não monta debugfs, não registra nomes ou IDs de processos e não tenta obter controle à força.

Se o relatório mostrar `uid=0`, `ADDFB2` e as duas recusas com `errno=13`, o processo conseguiu criar um framebuffer. O kernel recusou a validação da exibição e a leitura da autorização. A consulta `GET_LEASE` não solicita acesso. Mudar a resolução ou escolher outro plano livre não concede esse acesso. Pode encerrar o Lab sem repetir o teste.

Durante uma exibição autorizada, o Lab verifica se o plano continua com a imagem do teste e se a autorização conhecida permanece válida. A perda de controle interrompe o teste. Se o supervisor também perder a autorização para retirar as barras, o Lab informa **Recovery unconfirmed**. O timeout e a combinação dos botões não devolvem ao processo uma autorização que o kernel revogou.

## Scope and recovery

This is an atomic DRM/KMS overlay test. Android keeps its own layers and services. No image from an Android window is used to emulate the pattern. No iOS session is started. A successful event does not prove the overlay was above every other layer. Visibility must be checked by a person. This test cannot validate full-screen iOS presentation, GPU buffer import, audio or a One UI compositor handoff.

The lab has its own Android UID, no declared permissions and no receiver or service. Only explicit foreground actions run a fixed executable from the installed package via an existing su. The executable accepts two fixed operations and a one-byte foreground handshake. It opens DRM cards and reads volume key state without capturing keystrokes. It has no external file, network, service, boot, firmware or settings commands. The guard checks the client's control channel independently of the UI. Root managers may keep their own grants or audit logs.

- Only an already active, unique DSI path with advancing CRTC sequence and an unused RGB overlay qualifies. A background framebuffer must remain present. The driver must accept both test-only proposals. No forced master request, mode change, primary-plane write, plane-order change or takeover of an occupied overlay is attempted.
- The native parent owns the device descriptor, framebuffer and idle-plane snapshot. Its worker has a 3 s display interval, a 1.35 s heartbeat limit and a 4.8 s absolute deadline. The deadline starts at worker launch, after the 15 s key rehearsal. Time to finish the removal ioctl is additional.
- During a live trial the worker rechecks the framebuffer, plane and controller roughly every 120 ms. It monitors the list of granted objects where supported. A denial, an incomplete list or loss of a previously observed grant ends the trial. The supervisor rechecks the attachment after the removal dry run. DRM does not provide a compare-and-swap operation here. The final check cannot exclude a concurrent change by another client.
- The parent stops its child on timeout, missing heartbeat, both volume keys, a lost input device or client cancellation. It removes only its own framebuffer from the selected plane. It checks the removal event, the original plane properties, the background framebuffer and the active timing. An unverified restoration is reported. A stuck kernel, blocked driver ioctl, simultaneous loss of both processes or device failure can defeat software recovery.
- KMS testing never requests root for the main Aster package. The KMS Lab build is published as a distinct Alpha. It never graduates automatically to Beta.

## Verification

The [build](../../.github/workflows/kms-lab.yml) compiles the ARM64 helper, UI and host tests, signs the APK, checks the pinned certificate and publishes the APK with SHA256SUMS. The Android build contains neither test fixtures nor an alternate privileged command shell. The main APK contains no KMS Lab executable.

The [Linux integration test](../tests/lab-vkms.c) must only run in a dedicated disposable VM with the VKMS driver and overlay support. It verifies the driver name and virtual connector before creating a background. Compile inside a Linux development environment with DRM UAPI headers using `cc -std=c11 -static -O2 -Wall -Wextra -Werror oneos/tests/lab-vkms.c -o lab-vkms`. Run the binary as the first client of the VM's VKMS card. The Linux 6.12.117 test used an isolated QEMU VM, virtual 800 × 600 output and the same overlay/monitor code. It exercised access denial to a second client, normal completion, early exit, worker crash, missed heartbeat and absolute timeout.

The VM also tests [DRM leases](https://docs.kernel.org/6.1/gpu/drm-uapi.html#drm-display-resource-leasing). VKMS rejected a grant of just one overlay. A grant containing the connector, CRTC, background plane and overlay allowed the worker to display and remove its pattern. In a separate trial the owner revoked the grant while the pattern was visible. The worker detected the loss, the revoked client could no longer restore the plane and the original owner removed the pattern using its independent descriptor. The test checked the idle state, original background and timing before closing the revoked descriptor.

Only the VM fixture creates or revokes grants. The Android supervisor shares its DRM access with the worker. No cooperating Android display owner or independent restoration path has been verified on the Galaxy S24 Ultra. Full Direct KMS stays locked.

This project uses Aster's [OneOS helpers](../README.md). See the [credits](../CREDITS.md).
