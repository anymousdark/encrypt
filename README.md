# Encrypt

Gestor de ficheiros do Anymous OS com criptografia GPG, em **GTK3** com o
tema **MacTahoe-Dark**. Abre como administrador (`pkexec`) para poder gerir
qualquer ficheiro do sistema.

![Captura](docs/screenshot.png)

## Funcionalidades

- Lista **agrupada por tipo**: Pastas, Documentos, Imagens, Áudio, Vídeo,
  Código, Arquivos, Executáveis, Tipos de letra, Chaves e seguros, Outros.
  Cada grupo tem cabeçalho e pode ser recolhido.
- Navegação com histórico, breadcrumbs e edição do caminho (`Ctrl+L`).
- Barra lateral com Início, Transferências, Documentos, Imagens, Música,
  Vídeos, Ambiente de trabalho, Sistema e Lixeira.
- Pesquisa, ficheiros ocultos (`Ctrl+H`) e colunas ordenáveis.
- Ícones por tipo de ficheiro.

### Criptografia

| Ação | Descrição |
|---|---|
| Encriptar… | GPG simétrico (AES-256) para `.gpg`; pastas são empacotadas em `.tar.gz` |
| Desencriptar | Restaura `.gpg` |
| Encriptar para chave… | GPG assimétrico para um destinatário |
| Assinar… | Assinatura destacada `.asc` |
| Verificar assinatura | Mostra o resultado do `gpg --verify` |
| Gerir chaves | Abre o Seahorse/KGpg, se instalado |

### Outras operações

Comprimir (ZIP/TAR.GZ/TAR.XZ), extrair, copiar/cortar/colar, renomear,
mover para o lixo, eliminar definitivamente (com confirmação), nova pasta,
propriedades.

## Atalhos

| Atalho | Ação |
|---|---|
| `Ctrl+L` | Editar caminho |
| `Ctrl+H` | Mostrar/ocultar ficheiros ocultos |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | Copiar / cortar / colar |
| `Ctrl+A` | Selecionar tudo |
| `Ctrl+Shift+N` | Nova pasta |
| `F2` | Renomear |
| `F5` | Atualizar |
| `Delete` | Mover para o lixo |
| `Shift+Delete` | Eliminar para sempre |
| `Backspace` | Subir |
| `Alt+←` / `Alt+→` | Voltar / avançar |

## Build e instalação

Requer `libgtk-3-dev`.

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build build -j1
sudo cmake --install build
sudo update-desktop-database /usr/local/share/applications
```

Pacote Debian: `encrypt-ui_2.0.0_amd64.deb`.

## Privilégios

O binário verifica `geteuid()`: se não for root, relança-se via `pkexec`
preservando as variáveis da sessão (Wayland, `HOME`, D-Bus). A política
`org.anymous.files.policy` pede autenticação de administrador em cada
execução.

## Limitações

- Cópia/movimento são síncronos (a interface espera pelo fim da operação).
- Pesquisa filtra a pasta atual; não é recursiva.
- Sem vista em grelha, miniaturas ou separadores.
