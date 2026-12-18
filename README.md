# Encrypt (Anymous OS)

Gestor de ficheiros baseado no **Nautilus 48.3** com identidade própria
(tema âmbar, vista em grelha por omissão), ações GPG no menu de contexto e a
mini app **Compressor Anymous**. Instala-se em `/usr/local` para coexistir com
o Nautilus do sistema.

## Funcionalidades

- Vista em grelha por omissão, tema âmbar Anymous, botões da janela à direita.
- Título "Encrypt" na barra lateral.
- Menu de contexto em português com:
  - **Criptografar…** / **Descriptografar** — GPG simétrico AES-256 (`.gpg`).
  - **Assinar…** — assinatura destacada em `.asc`.
  - **Verificar assinatura** — resultado do `gpg --verify`.
  - **Criar chave GPG…** — gera uma chave RSA 2048.
  - **Comprimir ao mínimo (Anymous)…** — abre o Compressor Anymous.
- Os diálogos confirmam com Enter.
- O instalador corrige o serviço D-Bus do sistema para que o atalho abra
  sempre o Encrypt.

## Compressor Anymous

Mini app GTK4 lançada pelo menu do Encrypt (ou pelo atalho
`/usr/local/bin/anymous-compressor`).

- **Modos de compressão**:
  - **Mínimo absoluto** — testa `XZ -9e` (LZMA2) e `Zstd --ultra -22 --long`
    e guarda o ficheiro menor.
  - **XZ máximo** — `LZMA2 -9e` (menor tamanho típico).
  - **Zstd máximo** — `--ultra -22 --long` (SIMD + threads).
  - **Rápido** — `Zstd -19` (SIMD + threads).
- Ficheiros únicos geram `.xz`/`.zst`; pastas e múltiplos ficheiros são
  empacotados em `.tar.xz`/`.tar.zst`; nunca sobrescreve ficheiros existentes.
- **Aceleração de hardware**: detecta CPU (SIMD/AVX/AES-NI e threads) e GPU;
  usa compressão vetorizada e multi-thread. Neste hardware (sem CUDA/nvCOMP/QAT)
  a aceleração é feita por SIMD no CPU.
- **Chave única no kernel**: calcula o SHA-256 do arquivo e registra-o como
  chave `user` no keyring do utilizador do kernel (`KEY_SPEC_USER_KEYRING`),
  com descrição `anymous-compressor:<arquivo>:<hash>`. Mostra o serial do
  kernel, permite verificar a chave contra o arquivo e removê-la.
  As chaves do kernel são voláteis (desaparecem ao reiniciar).

## Conteúdo do repositório

- `nautilus-encrypt-actions/encrypt-anymous.patch` — patch sobre o Nautilus 48.3
  (ações GPG, menu, tema, botões à direita, traduções pt_BR/pt).
- `compressor/` — código da mini app (`anymous-compressor`,
  `anymous_compressor.py`, `.desktop` e ícone SVG).
- `SHA256SUMS` — hash do `.deb` atual.

## Instalação

```bash
sudo apt install ./encrypt_48.3-anymous5_amd64.deb
```

Dependências relevantes: `python3-gi`, `gir1.2-gtk-4.0`, `xz-utils`, `zstd`,
`tar` (incluídas no `Depends` do pacote).

## Build

```bash
# a partir do fonte do Nautilus 48.3
patch -p1 < nautilus-encrypt-actions/encrypt-anymous.patch
meson setup build && ninja -C build
DESTDIR=staging sudo ninja -C build install
# instalar compressor/
sudo install -Dm755 compressor/anymous-compressor /usr/local/bin/anymous-compressor
sudo install -Dm644 compressor/anymous_compressor.py /usr/local/lib/anymous-compressor/anymous_compressor.py
sudo install -Dm644 compressor/anymous-compressor.desktop /usr/local/share/applications/anymous-compressor.desktop
sudo install -Dm644 compressor/anymous-compressor.svg /usr/local/share/icons/hicolor/scalable/apps/anymous-compressor.svg
```
