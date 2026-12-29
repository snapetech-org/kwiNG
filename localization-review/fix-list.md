# Localization fix list

Audit of 2026-12-28. This was the list of what to fix.

## Status, 2026-12-29

Machine fixes by `gpt-6-luna` were applied: 210 translations changed. 6 listed items were judged correct as they stand (mostly names and loanwords) and left alone; 6 were skipped because the catalog already handles them another way (plural forms). Variables and alphabets were checked by script; no native speaker has reviewed the wording. The findings below are the original audit.

## How this was checked

- **Scripted checks, every string:** 123,554 translations across 47 locales.
- **Model review, sample only:** `gpt-6-luna` read 1,880 translations (1.5% of the total). Strings outside the sample have not been reviewed for meaning.
- Findings are machine judgements. Confirm each before changing it.
- `fix-list.json` beside this file lists every item.

## Summary

| Check | Translations | Distinct strings |
| --- | ---: | ---: |
| Missing | 115 | 94 |
| Left in English or wrong script | 49 | 3 |
| Model review: high | 23 | |
| Model review: medium | 35 | |

## Model review findings

| Severity | Locale | Key | English | Now | Problem | Suggested |
| --- | --- | --- | --- | --- | --- | --- |
| high | ca@valencia | `Pasting this text may run commands.` | `Pasting this text may run commands.` | `L'apegades d'este text podria executar ordres.` | “L'apegades” is malformed here, and its feminine singular verb does not agree with the action noun. | `Apegar este text podria executar ordres.` |
| high | cs | `@label:colorSelection Text` | `Selection Text` | `Barva textu výběru` | This says “selection text color,” adding a color setting absent from the source. | `Text výběru` |
| high | fr | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `recherche toutes les sorties du terminal historique volets` | The phrase is a broken sequence of nouns and does not convey the search scope clearly. | `rechercher dans tout l’historique des sorties du terminal et dans les volets` |
| high | he | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `חיפוש בכל פלט המסוף היסטוריה חלוניות` | The phrase is an ungrammatical string of nouns and does not clearly express the search scope. | `חיפוש בכל היסטוריית הפלט של המסוף ובכל החלוניות` |
| high | hi | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `खोज सभी टर्मिनल आउटपुट इतिहास पैनल` | The words are in the wrong order and do not form a grammatical search phrase. | `टर्मिनल आउटपुट के पूरे इतिहास और सभी पैनलों में खोजें` |
| high | hu | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `keresés az összes panel terminálkimenetében előzmények` | The phrase is ungrammatical and does not clearly express searching all terminal output history panes. | `keresés az összes terminálkimeneti előzménypanelben` |
| high | it | `@infoChoose opaque text, background, and terminal colors.` | `Choose opaque text, background, and terminal colors.` | `Scegli un primo piano opaco, uno sfondo e tutti i 16 colori del terminale.` | It adds a foreground color and all 16 terminal colors, absent from the source. | `Scegli colori opachi per il testo, lo sfondo e il terminale.` |
| high | pl | `@info:keywordsbroadcast multi paste selected terminals` | `broadcast multi paste selected terminals` | `rozsyłanie wklejanie do wielu wybrane terminale` | The keyword list is rendered as an incoherent string of Polish words. | `rozgłaszanie wklejania do wielu wybranych terminali` |
| high | pt | `@info:keywordsbroadcast multi paste selected terminals` | `broadcast multi paste selected terminals` | `difusão colagem múltipla terminais selecionados` | The keyword list is rendered as an incoherent string of Portuguese words. | `difusão colagem múltipla terminais selecionados` |
| high | ru | `@actionFocus Pane Right` | `Focus Pane Right` | `Перейти к створке справа` | "Створка" means a shutter or sash, not a UI pane. | `Перейти к панели справа` |
| high | ru | `@info:keywordsbroadcast multi paste selected terminals` | `broadcast multi paste selected terminals` | `трансляция одновременная вставка выбранные терминалы` | The keyword list is rendered as an incoherent string of Russian words. | `трансляция одновременной вставки в выбранные терминалы` |
| high | ru | `Unreadable checkpoint archived locally. Inspect its effects …` | `Unreadable checkpoint archived locally. Inspect its effects before starting another run.` | `Нечитаемая контрольная точка сохранена в локальном архиве. Проверьте последствия выполнени…` | "Инструкцию" means an instruction, not a run or execution. | `Нечитаемая контрольная точка сохранена в локальном архиве. Проверьте её последствия, прежд…` |
| high | sl | `@infoShowing the first character.` | `Showing the first character.` | `Prikazan je %1 znak.` | Adds %1, which is absent from the English source. | `Prikazan je prvi znak.` |
| high | sr | `@infoShowing the first character.` | `Showing the first character.` | `Приказан је први %1 знак.` | Adds %1, which is absent from the English source. | `Приказан је први знак.` |
| high | sr | `Only user-owned terminal presets can be removed.` | `Only user-owned terminal presets can be removed.` | `Уклонити се могу само кориснична претподешавања терминала.` | "Кориснична" is malformed; the adjective should agree with the plural noun. | `Уклонити се могу само претподешавања терминала у власништву корисника.` |
| high | sr@ijekavian | `@infoShowing the first character.` | `Showing the first character.` | `Приказан је први %1 знак.` | Adds %1, which is absent from the English source. | `Приказан је први знак.` |
| high | sr@ijekavian | `Only user-owned terminal presets can be removed.` | `Only user-owned terminal presets can be removed.` | `Уклонити се могу само кориснична претподешавања терминала.` | "Кориснична" is malformed; the adjective should agree with the plural noun. | `Уклонити се могу само претподешавања терминала у власништву корисника.` |
| high | sr@ijekavianlatin | `@infoShowing the first character.` | `Showing the first character.` | `Prikazan je prvi %1 znak.` | Adds an unsupported %1 placeholder and changes the sentence to “first %1 character.” | `Prikazan je prvi znak.` |
| high | sr@ijekavianlatin | `@label:spinboxSilence timeout (seconds):` | `Silence timeout (seconds):` | `Prekovrijeme tišine (u sekundama):` | “Prekovrijeme” means overtime, not a timeout. | `Istek čekanja tišine (u sekundama):` |
| high | sr@latin | `@infoShowing the first character.` | `Showing the first character.` | `Prikazan je prvi %1 znak.` | Adds an unsupported %1 placeholder and changes the sentence to “first %1 character.” | `Prikazan je prvi znak.` |
| high | sr@latin | `@label:spinboxSilence timeout (seconds):` | `Silence timeout (seconds):` | `Prekovreme tišine (u sekundama):` | “Prekovreme” means overtime, not a timeout. | `Istek čekanja tišine (u sekundama):` |
| high | vi | `@labelForward command timeout in seconds` | `Forward command timeout in seconds` | `Giới hạn thời gian chạy lệnh chính (giây)` | “Lệnh chính” means main command, not a forwarded command. | `Thời gian chờ lệnh được chuyển tiếp tính bằng giây` |
| high | zh_CN | `Agent query timed out.` | `Agent query timed out.` | `查询 SSH 代理超时。` | Adds SSH and changes the general agent query into an SSH agent query. | `代理查询超时。` |
| medium | ca@valencia | `@infoLocal workflow document exported.` | `Local workflow document exported.` | `S’ha exportat el document local de fluxos de treball.` | The plural “fluxos de treball” changes the source’s singular workflow document. | `S’ha exportat el document local de flux de treball.` |
| medium | da | `@infoSaved checkpoint · %1 · %2 steps completed or skipped. …` | `Saved checkpoint · %1 · %2 steps completed or skipped. A mismatched recipe, shell or direc…` | `Gemt kontrolpunkt · %1 · %2 trin gennemført eller sprunget over. Kørslen kan kun genoptage…` | The source says resumption is impossible when recipe, shell, or directory mismatches; this says they must match. | `Gemt kontrolpunkt · %1 · %2 trin gennemført eller sprunget over. Kørslen kan ikke genoptag…` |
| medium | da | `@item color schemeCopy of %1` | `Copy of %1` | `Kopi av %1` | “Kopi av” is Norwegian; the Danish phrase uses “af.” | `Kopi af %1` |
| medium | fa | `Open a reviewed running container by exact hexadecimal ID.` | `Open a reviewed running container by exact hexadecimal ID.` | `یک کانتینر بازبینی‌شده و در حال اجرا را با شناسهٔ دقیق شانزده‌شانزدهی آن باز کنید.` | The hexadecimal term is duplicated, producing an unnatural and incorrect phrase. | `یک کانتینرِ بازبینی‌شده و در حال اجرا را با شناسهٔ دقیق شانزده‌شانزدهی آن باز کنید.` |
| medium | fi | `@actionMonitor Next Period of Silence` | `Monitor Next Period of Silence` | `Ilmoita seuraavasta hiljaisesta jaksosta` | The translation changes monitoring for silence into a notification about a quiet period. | `Seuraa seuraavaa hiljaista jaksoa` |
| medium | hu | `Paste Multiple Lines?` | `Paste Multiple Lines?` | `Beilleszti a többsoros szöveget?` | This asks whether it will paste, rather than prompting whether to paste multiple lines. | `Több sor beillesztése?` |
| medium | ka | `@info:tooltipMonitoring silence` | `Monitoring silence` | `სიჩუმისა და აქტივობის მონიტორინგი` | This says monitoring both silence and activity, changing the feature’s meaning. | `სიჩუმის მონიტორინგი` |
| medium | ka | `The remote destination now exists.` | `The remote destination now exists.` | `დისტანციურ დანიშნულების მისამართზე ფაილი უკვე არსებობს.` | It says a file exists at the destination, narrowing the meaning of “destination.” | `დისტანციური დანიშნულების ადგილი ახლა უკვე არსებობს.` |
| medium | ms | `%1 authenticated guests. Share another one-time invitation o…` | `%1 authenticated guests. Share another one-time invitation or revoke individual guests.` | `%1 tetamu telah disahkan. Kongsi satu lagi jemputan sekali guna atau tarik balik akses tet…` | Authenticated means the guests are verified, not merely that they have been authenticated. | `%1 tetamu yang telah disahkan. Kongsi satu lagi jemputan sekali guna atau tarik balik akse…` |
| medium | ms | `Reviewed command timeout reached. Stopping its owned termina…` | `Reviewed command timeout reached. Stopping its owned terminal; inspect any effects.` | `Had masa yang telah disemak untuk perintah ini telah dicapai. Terminal milik perintah itu …` | “Had masa” is awkward and does not correctly express a command timeout. | `Had masa untuk perintah yang telah disemak telah dicapai. Terminal milik perintah itu seda…` |
| medium | nb | `@action:buttonGenerate new` | `Generate new` | `Generer ny` | The imperative form is incorrect in Norwegian Bokmål. | `Generer en ny` |
| medium | nb | `@info:accessibilityThis pane already has the maximum of eigh…` | `This pane already has the maximum of eight watches.` | `Denne ruten har allerede åtte overvåkinger, som er det maksimale antallet.` | “Overvåkinger” means monitoring or surveillance, not individual watches. | `Denne ruten har allerede nådd maksimum på åtte overvåkere.` |
| medium | nl | `%1 inline graphic is visible. No text alternative is availab…` | `%1 inline graphic is visible. No text alternative is available.` | `Er is %1 inlineafbeelding zichtbaar. Er is geen alternatieve tekst beschikbaar.` | The translation makes the graphic sound like an inline image, not an inline graphic. | `Er is %1 inlinegrafiek zichtbaar. Er is geen alternatieve tekst beschikbaar.` |
| medium | nl | `@info:accessibilityEnter a passphrase with at least 12 chara…` | `Enter a passphrase with at least 12 characters.` | `Voer een wachtzin van minstens 12 tekens in.` | “Wachtzin” is not the usual term for a passphrase in this security context. | `Voer een wachtwoordzin van minstens 12 tekens in.` |
| medium | nl | `Reviewed command timeout reached. Stopping its owned termina…` | `Reviewed command timeout reached. Stopping its owned terminal; inspect any effects.` | `De gecontroleerde tijdslimiet voor het commando is bereikt. De bijbehorende terminal wordt…` | “Gecontroleerde tijdslimiet” suggests a checked limit rather than the reviewed command timing out. | `De time-out voor het beoordeelde commando is bereikt. De bijbehorende terminal wordt gesto…` |
| medium | nn | `@action:buttonGenerate new` | `Generate new` | `Generer ny` | The imperative form is incorrect in Norwegian Nynorsk. | `Generer ein ny` |
| medium | nn | `@info:accessibilityThis pane already has the maximum of eigh…` | `This pane already has the maximum of eight watches.` | `Ruta har allereie nådd grensa på åtte overvakingar.` | “Overvakingar” means monitoring or surveillance, not individual watches. | `Ruta har allereie nådd maksimum på åtte overvakarar.` |
| medium | nn | `Reviewed command timeout reached. Stopping its owned termina…` | `Reviewed command timeout reached. Stopping its owned terminal; inspect any effects.` | `Den gjennomgåtte tidsgrensa for kommandoen er nådd. Stoppar terminalen som høyrer til komm…` | The second sentence says the terminal is being stopped, but the subject is missing. | `Tidsgrensa for den gjennomgåtte kommandoen er nådd. Terminalen som høyrer til kommandoen, …` |
| medium | nn | `Sharing resumed with viewport-only text; retained history is…` | `Sharing resumed with viewport-only text; retained history is no longer sent.` | `Delinga held fram med berre teksten i det synlege området. Historikken som er teken vare p…` | “Held fram” means continued, not resumed after being paused. | `Delinga er teken opp att med berre teksten i det synlege området. Historikken som er teken…` |
| medium | pl | `@option:checkInclude alternate-screen apps (editors, TUIs)` | `Include alternate-screen apps (editors, TUIs)` | `Udostępniaj aplikacje korzystające z ekranu alternatywnego (edytory, aplikacje TUI)` | Changes "include" to "share," altering the setting's action. | `Uwzględniaj aplikacje korzystające z ekranu alternatywnego (edytory, aplikacje TUI)` |
| medium | pl | `Could not allocate terminal state.` | `Could not allocate terminal state.` | `Nie można przydzielić pamięci na stan terminala.` | Adds memory allocation, which the English message does not specify. | `Nie można przydzielić stanu terminala.` |
| medium | pl | `Local extension state cleared. No guest was run.` | `Local extension state cleared. No guest was run.` | `Wyczyszczono lokalny stan rozszerzenia. Nie uruchomiono żadnego modułu gościa.` | "Moduł gościa" means a guest module, not guest code. | `Wyczyszczono lokalny stan rozszerzenia. Nie uruchomiono żadnego kodu gościa.` |
| medium | pt | `Could not allocate terminal state.` | `Could not allocate terminal state.` | `Não foi possível reservar memória para o estado do terminal.` | Adds memory allocation, which the English message does not specify. | `Não foi possível alocar o estado do terminal.` |
| medium | pt | `Provider refused the verified seek.` | `Provider refused the verified seek.` | `O fornecedor recusou o posicionamento verificado.` | "Posicionamento" suggests placement or positioning, not seeking to a location. | `O fornecedor recusou a procura verificada.` |
| medium | ru | `@infoSaved locally. Avoid storing passwords or tokens in sni…` | `Saved locally. Avoid storing passwords or tokens in snippets.` | `Фрагмент сохранён локально. Не храните пароли и токены во фрагментах.` | Adds that the saved item is a snippet, which the English does not say. | `Сохранено локально. Не храните пароли и токены во фрагментах.` |
| medium | ru | `Could not allocate terminal state.` | `Could not allocate terminal state.` | `Не удалось выделить память под состояние терминала.` | Adds memory allocation, which the English message does not specify. | `Не удалось выделить ресурсы для состояния терминала.` |
| medium | ru | `Review the current non-private pane and refresh its metadata…` | `Review the current non-private pane and refresh its metadata before running this extension…` | `Перед запуском расширения проверьте текущую панель вне приватного сеанса и обновите её мет…` | "Вне приватного сеанса" does not clearly mean the pane is non-private. | `Перед запуском этого расширения проверьте текущую неп приватную панель и обновите её метад…` |
| medium | sk | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `hľadať vo všetkých výstupoch terminálu história panely` | The word order makes the phrase ungrammatical and unclear. | `hľadať v histórii všetkých výstupov terminála` |
| medium | sl | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `iskanje po vseh izpisih terminala zgodovina plošče` | The word order makes the phrase ungrammatical and unclear. | `iskanje po zgodovini vseh izpisov terminala` |
| medium | sl | `The default terminal preset is managed by the system.` | `The default terminal preset is managed by the system.` | `Privzeto prednastavitev terminala upravlja sistem.` | The adjective and noun disagree in gender; "prednastavitev" is feminine. | `Privzeto prednastavitev terminala upravlja sistem.` |
| medium | sr | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `претрага целог излаза терминала историја окна` | The word order makes the phrase ungrammatical and unclear. | `претрага историје целокупног излаза терминала` |
| medium | sr@ijekavian | `@info:keywordssearch all terminal output history panes` | `search all terminal output history panes` | `претрага целог излаза терминала историја окна` | The word order makes the phrase ungrammatical and unclear. | `претрага историје цјелокупног излаза терминала` |
| medium | vi | `@info:accessibilityThere are no unsaved preset changes to re…` | `There are no unsaved preset changes to reset.` | `Không có thay đổi nào chưa lưu đối với cấu hình đặt sẵn để đặt lại.` | “Đặt lại” is awkward here and suggests setting something again rather than resetting changes. | `Không có thay đổi nào chưa lưu trong cấu hình đặt sẵn cần đặt lại.` |
| medium | vi | `@infoA target changed or is no longer eligible. No text was …` | `A target changed or is no longer eligible. No text was sent; refresh the recipient list.` | `Một ô đích đã thay đổi hoặc không còn đủ điều kiện. Chưa gửi văn bản nào; hãy làm mới danh…` | Changes the target into a pane and the recipient into a receiving pane. | `Một mục tiêu đã thay đổi hoặc không còn đủ điều kiện. Chưa gửi văn bản nào; hãy làm mới da…` |
| medium | vi | `@infoSet by terminal application` | `Set by terminal application` | `Do ứng dụng chạy trong thiết bị đầu cuối đặt` | The word order is unnatural and makes the source of the setting unclear. | `Được đặt bởi ứng dụng đầu cuối` |

## Missing

No translation; users see english.

By locale: sk 40, nn 38, sr@ijekavianlatin 17, sr@ijekavian 17, sv 1, hu 1, de 1

| Catalog | Key | English | Locales |
| --- | --- | --- | --- |
| `po:kwi-terminal.po` | `Close each placeholder with }. Use {{ and }} for literal bra…` | `Close each placeholder with }. Use {{ and }} for literal braces.` | de, hu, sv |
| `po:kwi.po` | `@label:textboxFont options` | `Font options` | nn, sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@title:windowSpecify Font Options` | `Specify Font Options` | nn, sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@action:buttonMore Font Actions` | `More Font Actions` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@action:inmenu %1 is the application nameOpen with %1` | `Open with %1` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@action:inmenuOpen Folder With…` | `Open Folder With…` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@action:inmenuOpen With…` | `Open With…` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@action:inmenuOther Application…` | `Other Application…` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@action:inmenuSpecify font options…` | `Specify font options…` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@label:colorCursor` | `Cursor` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@label:colorCursor:` | `Cursor:` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@label:colorText Under Cursor` | `Text Under Cursor` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@label:colorText under cursor:` | `Text under cursor:` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@title:menuOpen Folder With` | `Open Folder With` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@title:menuOpen With` | `Open With` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@title:windowClose Pane?` | `Close Pane?` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `Forge Dark High Contrast` | `Forge Dark High Contrast` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `Forge Light High Contrast` | `Forge Light High Contrast` | sr@ijekavian, sr@ijekavianlatin |
| `po:kwi.po` | `@action:buttonClear pinned actions` | `Clear pinned actions` | nn |
| `po:kwi.po` | `@action:buttonContinue in private terminal…` | `Continue in private terminal…` | sk |
| `po:kwi.po` | `@info%1 pinned action. Pin or unpin in the action picker.` | `%1 pinned action. Pin or unpin in the action picker.` | nn |
| `po:kwi.po` | `@info:accessibilityConnection type` | `Connection type` | sk |
| `po:kwi.po` | `@info:accessibilityEnable custom window size to change the n…` | `Enable custom window size to change the number of columns.` | nn |
| `po:kwi.po` | `@info:accessibilityEnable custom window size to change the n…` | `Enable custom window size to change the number of rows.` | nn |
| `po:kwi.po` | `@info:accessibilityHost reached from the SSH server` | `Host reached from the SSH server` | sk |
| `po:kwi.po` | `@info:accessibilityLoopback listening port` | `Loopback listening port` | sk |
| `po:kwi.po` | `@info:accessibilityRemote target port` | `Remote target port` | sk |
| `po:kwi.po` | `@info:accessibilityRequested key lifetime` | `Requested key lifetime` | sk |
| `po:kwi.po` | `@info:accessibilitySaved connection name` | `Saved connection name` | sk |
| `po:kwi.po` | `@info:placeholderAliases from SSH config and static includes…` | `Aliases from SSH config and static includes…` | sk |
| `po:kwi.po` | `@info:placeholderConnection name` | `Connection name` | sk |
| `po:kwi.po` | `@infoA bell in an unfocused terminal also sends a desktop no…` | `A bell in an unfocused terminal also sends a desktop notification, which System Settings c…` | nn |
| `po:kwi.po` | `@infoA hidden tab bar can be brought back with %1, or you ca…` | `A hidden tab bar can be brought back with %1, or you can access application settings from …` | nn |
| `po:kwi.po` | `@infoCannot start ssh-add. Check the identity path and provi…` | `Cannot start ssh-add. Check the identity path and provider.` | sk |
| `po:kwi.po` | `@infoConnection removed.` | `Connection removed.` | sk |
| `po:kwi.po` | `@infoConnection saved.` | `Connection saved.` | sk |
| `po:kwi.po` | `@infoCould not remove the connection.` | `Could not remove the connection.` | sk |
| `po:kwi.po` | `@infoCould not save. Enter a name and a valid SSH destinatio…` | `Could not save. Enter a name and a valid SSH destination without command-line options.` | sk |
| `po:kwi.po` | `@infoDiscovered names are a static index, not verified route…` | `Discovered names are a static index, not verified routes. Conditional configuration, dynam…` | sk |
| `po:kwi.po` | `@infoInstall the selected provider on this machine before co…` | `Install the selected provider on this machine before connecting.` | sk |
| `po:kwi.po` | `@infoListens only on 127.0.0.1. Keep the tunnel tab open; cl…` | `Listens only on 127.0.0.1. Keep the tunnel tab open; close it to stop forwarding.` | sk |
| `po:kwi.po` | `@infoLocking the shared agent may prevent other apps and aut…` | `Locking the shared agent may prevent other apps and automated connections from authenticat…` | sk |
| `po:kwi.po` | `@infoMiddle-click paste also works with this option off.` | `Middle-click paste also works with this option off.` | nn |
| `po:kwi.po` | `@infoMosh must also be available on the remote host and perm…` | `Mosh must also be available on the remote host and permitted by its network.` | sk |
| `po:kwi.po` | `@infoOpen a new tab using the system's SSH client. Host chec…` | `Open a new tab using the system's SSH client. Host checks, authentication, ports and jump …` | sk |
| `po:kwi.po` | `@infoRemoves the chosen identity from the shared agent, not …` | `Removes the chosen identity from the shared agent, not the key file. Existing clients may …` | sk |
| `po:kwi.po` | `@infoThe installed ssh-add client prompts for any passphrase…` | `The installed ssh-add client prompts for any passphrase in a private terminal pane. Lifeti…` | sk |
| `po:kwi.po` | `@infoUnlocking affects the shared agent, not the application…` | `Unlocking affects the shared agent, not the application window.` | sk |
| `po:kwi.po` | `@infoUse the interactive SFTP console to list, upload or dow…` | `Use the interactive SFTP console to list, upload or download files.` | sk |
| `po:kwi.po` | `@infoYou can access application settings from the context me…` | `You can access application settings from the context menu.` | nn |
| `po:kwi.po` | `@item1 hour` | `1 hour` | sk |
| `po:kwi.po` | `@item15 minutes` | `15 minutes` | sk |
| `po:kwi.po` | `@item8 hours` | `8 hours` | sk |
| `po:kwi.po` | `@item:inlistboxKonsole Color Schemes (*.colorscheme)` | `Konsole Color Schemes (*.colorscheme)` | nn |
| `po:kwi.po` | `@item:inlistboxOpen a new tab` | `Open a new tab` | nn |
| `po:kwi.po` | `@item:inlistboxOpen a new window` | `Open a new window` | nn |
| `po:kwi.po` | `@itemAgent default` | `Agent default` | sk |
| `po:kwi.po` | `@itemLocal SOCKS proxy (ssh)` | `Local SOCKS proxy (ssh)` | sk |
| `po:kwi.po` | `@itemLocal port forwarding (ssh)` | `Local port forwarding (ssh)` | sk |
| `po:kwi.po` | `@itemRoaming shell (mosh)` | `Roaming shell (mosh)` | sk |
| `po:kwi.po` | `@itemSFTP file-transfer console (sftp)` | `SFTP file-transfer console (sftp)` | sk |
| `po:kwi.po` | `@itemSSH terminal (ssh)` | `SSH terminal (ssh)` | sk |
| `po:kwi.po` | `@label:colorBright Black` | `Bright Black` | nn |
| `po:kwi.po` | `@label:colorBright Blue` | `Bright Blue` | nn |
| `po:kwi.po` | `@label:colorBright Cyan` | `Bright Cyan` | nn |
| `po:kwi.po` | `@label:colorBright Green` | `Bright Green` | nn |
| `po:kwi.po` | `@label:colorBright Magenta` | `Bright Magenta` | nn |
| `po:kwi.po` | `@label:colorBright Red` | `Bright Red` | nn |
| `po:kwi.po` | `@label:colorBright White` | `Bright White` | nn |
| `po:kwi.po` | `@label:colorBright Yellow` | `Bright Yellow` | nn |
| `po:kwi.po` | `@label:colorFaint Black` | `Faint Black` | nn |
| `po:kwi.po` | `@label:colorFaint Red` | `Faint Red` | nn |
| `po:kwi.po` | `@label:listboxAgent lifetime` | `Agent lifetime` | sk |
| `po:kwi.po` | `@label:listboxWhen opened by other applications:` | `When opened by other applications:` | nn |
| `po:kwi.po` | `@label:spinboxLocal port` | `Local port` | sk |
| `po:kwi.po` | `@label:textboxSaved name (optional)` | `Saved name (optional)` | sk |
| `po:kwi.po` | `@option:checkAlways show KeyToolBar` | `Always show KeyToolBar` | nn |
| `po:kwi.po` | `@option:checkConfirm pasting multiple lines` | `Confirm pasting multiple lines` | nn |
| `po:kwi.po` | `@option:checkConfirm quit when a command is running` | `Confirm quit when a command is running` | nn |
| `po:kwi.po` | `@option:checkCopy mouse-selected text to clipboard` | `Copy mouse-selected text to clipboard` | nn |
| `po:kwi.po` | `@option:checkFlash the terminal border on bell` | `Flash the terminal border on bell` | nn |
| `po:kwi.po` | `@option:checkI reviewed this shared-agent action` | `I reviewed this shared-agent action` | sk |
| `po:kwi.po` | `@option:checkReconnect after interrupted SSH shell` | `Reconnect after interrupted SSH shell` | sk |
| `po:kwi.po` | `@option:checkRequire Ctrl when clicking links` | `Require Ctrl when clicking links` | nn |
| `po:kwi.po` | `@option:checkRequire agent confirmation for each use` | `Require agent confirmation for each use` | sk |
| `po:kwi.po` | `@option:checkShow pane headers` | `Show pane headers` | nn |
| `po:kwi.po` | `@option:checkShow status icons` | `Show status icons` | nn |
| `po:kwi.po` | `@option:checkUse custom size for new windows` | `Use custom size for new windows` | nn |
| `po:kwi.po` | `@title:groupAction palette` | `Action palette` | nn |
| `po:kwi.po` | `@title:groupBell` | `Bell` | nn |
| `po:kwi.po` | `@title:groupKeyToolBar` | `KeyToolBar` | nn |
| `po:kwi.po` | `@title:groupWindows` | `Windows` | nn |
| `po:kwi.po` | `@title:windowConnections and Tunnels` | `Connections and Tunnels` | sk |
| `po:kwi.po` | `@title:windowImport Color Scheme` | `Import Color Scheme` | nn |

## Left in English or wrong script

Identical to english, or no characters of the language's script; check, some are names.

By locale: zh_CN 2, sr@latin 2, sl 2, ar 2, zh_TW 1, vi 1, uz 1, uk 1, ug 1, tr 1, th 1, sv 1, sr 1, sk 1, ru 1, pt_BR 1, pt 1, pl 1, nn 1, nl 1, nb 1, ms 1, lv 1, lt 1, ko 1, kk 1, ka 1, ja 1, it 1, id 1, hu 1, hi 1, he 1, fr 1, fi 1, fa 1, es 1, de 1, da 1, cs 1, ca@valencia 1, ca 1, bn 1, bg 1, az 1

| Catalog | Key | English | Locales |
| --- | --- | --- | --- |
| `po:kwi.po` | `Secret Service (secret-tool)` | `Secret Service (secret-tool)` | ar, az, bg, bn, ca, ca@valencia, cs, da +37 |
| `po:kwi.po` | `@info color scheme preview. Keep the shell command syntax in…` | `user@host:~/Documents $ echo "Hello, world"` | ar, sl, zh_CN |
| `po:kwi.po` | `@itemSSH terminal (ssh)` | `SSH terminal (ssh)` | sr@latin |
