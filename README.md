# AbsoluteSecureChat

[中文](#zh) · [English](#en) · [Français](#fr) · [Русский](#ru)

<a name="zh"></a>

## 按下「发送」之前，谁已经读过这句话？

输入法可能比收件人更早读到整句话。对方读完以后，终端的滚动记录里还可能留着一份原文。**AbsoluteSecureChat（绝对安全聊天系统）** 是一个开源通信项目。我们希望从你选中第一个字母起，一直保护这条消息，直到对方读完、明文消失。

> **Windows x64 实验版可运行。** [构建、使用与已知限制](docs/Windows.md) · 程序不保存会话密钥和聊天记录，退出、崩溃或断电后无法恢复。下文也包含跨平台设计目标。「绝对安全」是项目愿景，协议尚未经过独立安全审计，请勿用于高风险通信。

大语言模型和其他 AI 技术的进步，让我们开始考虑一种极端情形。如果政府、大型机构或企业有能力实时监听并分析全社会的通信，连输入法服务商也参与其中，个人该怎样保护通信隐私？

构思 → 输入设备 → **输入软件 → 通信工具 → 分发链路 → 接收方**

保护从输入软件开始。我们假定观察者掌握全部源码、协议和扰乱策略，能记录、重放和篡改网络流量。两端处理明文和密钥的环境仍需可信。若硬件或操作系统已被控制，或有人能同时录下键盘布局和手指动作，应用就无法保证输入保密。这也是[端到端加密的局限][limits]。

### 明文何时可见

1. **选键时**，用户通过触摸、鼠标或方向键选定位置，由内置输入法把位置转换为字符，绕开第三方输入法。首版只提供自主开发的虚拟键盘和英文输入。键盘全程无声、无振动，每次输入后重新随机排列字母和符号。
2. **输入过程中**，原文只在键盘的专用预览区实时显示。每次启动时，程序用密码学安全随机源重新组合多套公开的映射策略。每次选键都更新映射规则和随机参数，让下一次映射难以从过去的记录推断。例如，`abd` 这一次可能对应一段 88 位的临时编码，下次输入时内容和长度都可以变。消息加密另行完成。
3. **确认时**，立即在本机加密并清空预览，发送者无法再调出原文。屏幕也不回显真实密文，只留下随机占位符。同样的 `abd` 可以显示为 `?+%`，也可以显示为 `#~!+&`。符号数与输入长度有时相同，有时不同。
4. **收件人打开时**，客户端按约定方案验证并解密，只允许一次连续阅读。关闭、失焦、锁屏、切到后台或检测到其他异常时，立即遮住原文，回到密文状态。即使中途崩溃或重启，也不再恢复这次阅读。应用无法阻止收件人[用另一台设备拍下屏幕][capture]。

### 原生编译，跨架构等价

目标是在 **Windows、Linux、Android 及类 Android 系统、macOS** 上原生编译并直接运行。底层核心不依赖图形界面，只保留必要的组件和库。以 x86-64 和 ARM64 为例，两端要能互相解密，拒绝同一份被篡改的消息，并执行相同的一次阅读规则。

纯终端客户端可以把虚拟键盘画成字符网格，用方向键移动、确认键选字，避免把正文交给命令行或写进历史记录。难点在于控制回显、滚动记录和失焦后的画面。终端无法满足这些条件时，改用最小的原生输入与显示界面。移动端还要处理触摸、锁屏和应用切换。拍摄功能独立提供，核心无需引入相机组件。

### 如果今天的经典密码全部失效

这是我们设计时采用的极限假设。默认方案计划采用后量子技术建立密钥、验证通信双方的身份，并对消息实施端到端认证加密。候选包括 [NIST 标准][pqc]中的 ML-KEM（密钥封装）和 ML-DSA（数字签名）。一旦正文加密算法失效，仅靠后量子密钥交换也保护不了正文。即便今天的后量子方案将来被攻破，系统也要能更换算法。

**[一次一密（One-Time Pad）][otp]** 是我们重点研究的另一条路径。双方要事先安全共享密钥并始终保密。密钥须来自真正的随机源，均匀分布、独立于消息，且长度至少等于消息长度。每一位只能用一次，即使程序崩溃也不能复用。满足这些条件时，对任意两条等长消息，观察者仅凭密文无法区分发送的是哪一条。消息认证仍需另行解决，长度和通信时间也可能暴露。

计划公开扩展接口和测试样例，方便用户自行编写、封装并编译专属输入策略或加密算法。输入策略可以只在本机生效。自定义加密方案须由双方明确选用相同版本，未经审查的实现默认关闭。

### 密文怎样送达

| 方式 | 设计思路 | 开源参考 |
| --- | --- | --- |
| 完全去中心化 | 设备直接同步，可通过蓝牙或本地 Wi-Fi 交换密文，无需中心服务器。 | [Briar][briar] |
| 间接隐秘通信 | 收件人建立单向队列，双方可在不同时间投递和取回密文，减少可关联的身份信息。 | [SimpleX SMP][smp] |
| 广播 | 按主题向多个节点分发密文，只有持有相应密钥的收件人能解密。 | [libp2p GossipSub][gossip] |
| NAT 打洞 | 借已有中转连接协调直连尝试，成功后切换到点对点传输。 | [libp2p DCUtR][dcutr] |
| 兼容中转 | 客户端与服务器建立 `C-S` 连接，支持单跳 `C-S-C` 和多跳 `C-S-S-...-C`。 | [Circuit Relay v2][relay]、[SimpleX 双跳路由][smp] |

这些项目提供设计参考。切换路径会改变哪些节点能看到地址、时间和流量大小。即便正文保密，观察者仍可能据此推断谁在与谁通信。

最小中转服务端（S 端）的目标是静默时常驻内存**远小于 1 MB**。在本机 Windows x64 的一次测试中，进程进入等待前主动请求系统回收驻留页，随后工作集约 0.20 MB，私有提交量约 0.90 MB。数字只适用于这次空闲测量。

### 想绕开文字输入时，优先离线拍摄

在设备完全断网时，把消息写在纸上，用计划提供的独立隐私相机拍下手稿，也可以直接拍摄要传递的画面。相机应跳过系统相册和云同步，移除[位置等元数据][photo]，在本机完成加密和认证。**只把加密后的照片交给联网设备发送。**

这样可以绕开输入法。照片本身仍可能通过笔迹和背景暴露身份，解密后也能被文字识别工具读取。若采用一次一密，一张 2 MB 的照片至少要消耗 2 MB 的一次性密钥。

[↑ 返回页首](#absolutesecurechat)

---

<a name="en"></a>

## Who sees your message before you press Send?

Your keyboard app may have read every word before the recipient sees a single letter. Once they finish reading, a copy may still sit in their terminal’s scrollback. **AbsoluteSecureChat** is an open-source messaging project. We aim to protect a message from the moment you select the first letter until the text disappears from the recipient’s screen.

> **Experimental Windows x64 build available.** [Windows guide in Chinese](docs/Windows.md). The app keeps no persistent session keys or chat history. A session cannot be recovered after exit, crash or power loss. The following sections also describe cross-platform goals. Absolute security remains an ambition. The protocol has not been independently audited. Do not rely on it for high-risk communications.

Advances in large language models and other AI systems have led us to consider an extreme scenario. If a government, large institution or company could monitor and analyse everyone’s communications in real time, even with help from keyboard providers, how could people keep their conversations private?

Thought → Input device → **Input software → Messaging client → Delivery network → Recipient**

Protection starts with the input software. We assume an observer knows the entire codebase, protocols and input randomisation rules and can record, replay or alter network traffic. We still have to trust the parts of both devices that handle plaintext and keys. A compromised device or a recording that captures both the keyboard layout and your movements can expose what you type. [End-to-end encryption has limits][limits].

### When the message is visible

1. **To enter a character**, select a position by touch, mouse or arrow keys. The first version will use its own virtual keyboard with built-in English input only. It will bypass third-party input methods, give no sound or vibration feedback and reshuffle letters and symbols after every selection.
2. **As you type**, only the keyboard’s preview area will show the live text. At each launch, the client will use a cryptographically secure random source to combine several public mapping strategies. It will refresh the rules and random parameters on every selection so that past inputs reveal little about the next mapping. For example, `abd` might have an 88-bit temporary representation this time and a different length and value next time. Message encryption is a separate step.
3. **When you confirm**, the client will immediately encrypt the message on your device and clear the preview. You won’t be able to reopen it. The screen will show only random placeholders, keeping the ciphertext itself out of view. For `abd`, you might see `?+%` or `#~!+&`. The length can match the input or differ from it.
4. **When the recipient opens the message**, their client will authenticate and decrypt it using the agreed scheme. They get one uninterrupted reading session. Closing the view, losing focus, locking the device, switching apps or detecting any other interruption will immediately hide the text. Only the encrypted state will remain. A crash or restart must never reopen that view. A recipient can still [photograph the screen][capture].

### Native builds with the same rules across architectures

We aim to compile and run natively on **Windows, Linux, Android and Android-based systems, and macOS**. The low-level core will need no graphical interface and only essential dependencies. For example, x86-64 and ARM64 clients must read each other’s messages, reject the same tampered message and enforce the same viewing rules.

A terminal-only client could draw a grid of keys. Arrow keys move the cursor and Enter selects a character, keeping the message out of shell commands and history. The hard part is controlling echo, scrollback and what stays visible when focus changes. Where a terminal cannot do that, a minimal native interface will handle input and display. Mobile clients also need to handle touch, screen locks and app switching. A separate camera app keeps camera dependencies out of the core.

### What if all classical cryptography failed today?

We design for that extreme scenario. The proposed default combines post-quantum key establishment and identity authentication with end-to-end authenticated encryption. Candidates include ML-KEM for key encapsulation and ML-DSA for signatures, both [standardised by NIST][pqc]. If the message cipher fails, post-quantum key establishment alone cannot protect the content. The design must also allow migration if today’s post-quantum schemes fail.

**The [one-time pad][otp] is a separate priority.** Both parties must securely share the pad in advance and keep it secret. It must be drawn uniformly from a true random source, independently of the message, and be at least as long as the message. Each bit can be used only once, even across crashes. Under these conditions, an observer cannot tell from the ciphertext alone which of two equal-length messages was sent. Authentication requires a separate mechanism. Length and timing can still be exposed.

We plan to publish interfaces and test examples so users can write, package and compile their own input strategies or ciphers. Input strategies can stay local. Both parties must explicitly choose the same version of a custom cryptographic scheme. Unreviewed implementations will be off by default.

### How ciphertext reaches the recipient

| Mode | Proposed delivery | Open-source reference |
| --- | --- | --- |
| Fully decentralised | Devices synchronise directly over Bluetooth or local Wi-Fi without a central server. | [Briar][briar] |
| Private, indirect delivery | A recipient creates a one-way queue. The parties can send and collect at different times while limiting linkable identifiers. | [SimpleX SMP][smp] |
| Broadcast | Peers distribute ciphertext by topic. Only recipients with the right keys can decrypt it. | [libp2p GossipSub][gossip] |
| NAT hole punching | Peers coordinate over an existing relay connection and switch to a direct link if successful. | [libp2p DCUtR][dcutr] |
| Relay support | Client–server links (`C-S`) support one hop (`C-S-C`) or several (`C-S-S-...-C`). | [Circuit Relay v2][relay], [SimpleX two-hop routing][smp] |

These projects inform the design. The route determines which nodes see addresses, timing and traffic volumes. An observer may still infer who is talking to whom.

The minimal relay targets **well below 1 MB** of idle resident memory. In one Windows x64 test, the process asked Windows to release resident pages before waiting. The idle working set was about 0.20 MB and private commit about 0.90 MB. These numbers describe that measurement only.

### To bypass text input, start with an offline photo

With the device fully offline, write the message on paper and photograph it, or photograph the subject directly. Our planned standalone privacy camera will bypass the photo library and cloud sync, strip [location metadata][photo] and other unnecessary details, then encrypt and authenticate the photo locally. **Transfer only the encrypted photo to a connected device for delivery.**

This skips the keyboard. Handwriting and background details can still identify you, and text recognition can read the decrypted image. With a one-time pad, a 2 MB photo consumes at least 2 MB of fresh key material.

[↑ Back to top](#absolutesecurechat)

---

<a name="fr"></a>

## Qui a déjà lu votre message quand vous appuyez sur « Envoyer » ?

Votre clavier logiciel peut connaître toute la phrase avant même que votre destinataire en voie la première lettre. Après la lecture, une copie peut subsister dans l’historique du terminal. **AbsoluteSecureChat** est un projet de messagerie open source. Notre objectif est de protéger le message dès la sélection de la première lettre et jusqu’à sa disparition de l’écran du destinataire.

> **Version expérimentale pour Windows x64 disponible.** [Guide Windows en chinois](docs/Windows.md). Aucune clé de session ni aucun historique de conversation ne sont enregistrés sur disque. Une fermeture, un plantage ou une coupure de courant met définitivement fin à la session. Ce texte présente aussi nos objectifs multiplateformes. La sécurité absolue reste une ambition. Le protocole n’a pas fait l’objet d’un audit indépendant. Évitez tout usage à haut risque.

Les progrès des grands modèles de langage et des autres techniques d’IA nous amènent à envisager un scénario extrême. Quelle vie privée nous resterait-il si un État, une grande institution ou une entreprise pouvait surveiller et analyser en temps réel les communications de toute une population, avec la participation des éditeurs de claviers logiciels ?

Pensée → Périphérique de saisie → **Logiciel de saisie → Messagerie → Réseau de distribution → Destinataire**

La protection commence au niveau du logiciel de saisie. Nous supposons qu’un observateur connaît tout le code source, les protocoles et les règles de brouillage, et qu’il peut enregistrer, rejouer ou modifier le trafic. Il faut encore pouvoir faire confiance aux composants qui traitent le texte en clair et les clés sur les deux appareils. Si le matériel ou le système est compromis, ou si une caméra filme le clavier et vos gestes, le texte saisi peut être reconstitué. [Le chiffrement de bout en bout a ses limites][limits].

### Quand le texte apparaît-il en clair ?

1. **Pour saisir un caractère**, on choisit une position au toucher, à la souris ou avec les flèches. La première version intégrera son propre clavier virtuel, limité à l’anglais. Aucun logiciel de saisie tiers ne recevra le texte. Le clavier restera silencieux, sans vibration, et redistribuera les lettres et les symboles au hasard après chaque saisie.
2. **Pendant la rédaction**, seul l’espace de prévisualisation du clavier affichera le texte en temps réel. À chaque démarrage, une source d’aléa cryptographiquement sûre servira à combiner plusieurs stratégies publiques de codage. Le client renouvellera les règles et les paramètres aléatoires à chaque sélection pour rendre la prochaine correspondance difficile à prévoir. Ainsi, `abd` pourra avoir un codage temporaire de 88 bits, puis un autre de longueur et de valeur différentes. Le chiffrement intervient séparément.
3. **Dès la confirmation**, le client chiffrera le message sur l’appareil et effacera l’aperçu. L’expéditeur ne pourra plus le relire. Le texte chiffré restera lui aussi hors de l’écran. Seuls des symboles aléatoires apparaîtront, par exemple `?+%` ou `#~!+&` pour `abd`. Leur nombre pourra coïncider ou non avec le nombre de caractères saisis.
4. **À l’ouverture**, le client du destinataire authentifiera et déchiffrera le message selon la méthode convenue pour une seule lecture continue. La fermeture, la perte de focus, le verrouillage, le passage en arrière-plan ou toute autre interruption détectée masqueront immédiatement le texte. Seule la version chiffrée subsistera. Même après un plantage ou un redémarrage, la lecture ne reprendra pas. Le destinataire pourra toujours [photographier l’écran][capture].

### Des versions natives, les mêmes exigences sur chaque architecture

Nous visons une compilation et une exécution natives sous **Windows, Linux, Android et ses dérivés, ainsi que macOS**. Le cœur de bas niveau pourra fonctionner sans interface graphique, avec les seules dépendances indispensables. Par exemple, les clients x86-64 et ARM64 devront pouvoir déchiffrer leurs messages respectifs, rejeter le même message altéré et appliquer les mêmes règles de lecture.

Dans un terminal, le clavier peut prendre la forme d’une grille. Les flèches déplacent le curseur et la touche Entrée valide un caractère. Le message reste ainsi hors de la ligne de commande et de son historique. La difficulté consiste à maîtriser l’écho, l’historique de défilement et l’affichage lorsque la fenêtre perd le focus. Si le terminal ne le permet pas, une interface native minimale assurera la saisie et l’affichage. Sur mobile, il faudra aussi gérer le tactile, le verrouillage et les changements d’application. La prise de vue restera dans une application distincte pour alléger le cœur.

### Et si toute la cryptographie classique cédait aujourd’hui ?

Nous retenons cette hypothèse extrême pour la conception. Par défaut, nous prévoyons d’associer des mécanismes post-quantiques d’établissement de clés et d’authentification des correspondants à un chiffrement authentifié de bout en bout. Parmi les candidats [normalisés par le NIST][pqc] figurent ML-KEM pour l’encapsulation de clés et ML-DSA pour les signatures. Si le chiffrement du contenu cède, l’établissement de clés post-quantique ne suffit plus à le protéger. Il faut aussi pouvoir remplacer les algorithmes post-quantiques actuels s’ils deviennent vulnérables.

**Le [masque jetable (One-Time Pad)][otp] est une priorité à part entière.** Les deux parties doivent au préalable partager de façon sûre une clé secrète au moins aussi longue que le message, tirée uniformément d’une source véritablement aléatoire et indépendante du message. Chaque bit ne doit servir qu’une fois, même en cas de plantage. À longueur donnée, le texte chiffré ne révèle alors rien du contenu. L’authentification exige un mécanisme distinct. La longueur et les horaires des échanges peuvent rester visibles.

Nous prévoyons de publier des interfaces et des exemples de tests pour que chacun puisse développer ses propres modules de saisie ou de chiffrement et les intégrer à sa version du logiciel. La stratégie de saisie peut rester locale. Pour un algorithme de chiffrement personnalisé, les deux parties devront choisir explicitement la même version. Les implémentations qui n’ont pas été examinées seront désactivées par défaut.

### Comment le message chiffré arrive à destination

| Mode | Acheminement envisagé | Projet libre de référence |
| --- | --- | --- |
| Décentralisation complète | Les appareils se synchronisent directement par Bluetooth ou Wi-Fi local, sans serveur central. | [Briar][briar] |
| Communication indirecte et discrète | Le destinataire crée une file à sens unique. Dépôt et retrait peuvent avoir lieu à des moments différents, en limitant les identifiants permettant de recouper les échanges. | [SimpleX SMP][smp] |
| Diffusion | Plusieurs nœuds relaient le contenu chiffré par sujet. Seuls les destinataires disposant des clés adéquates peuvent le déchiffrer. | [libp2p GossipSub][gossip] |
| Traversée de NAT (hole punching) | Les appareils se coordonnent via un relais existant, puis passent en liaison directe si la tentative réussit. | [libp2p DCUtR][dcutr] |
| Relais | Les liaisons client-serveur (`C-S`) permettent de passer par un relais (`C-S-C`) ou plusieurs (`C-S-S-...-C`). | [Circuit Relay v2][relay], [double relais de SimpleX][smp] |

Ces projets guident notre réflexion. Selon le trajet, différents nœuds voient les adresses, les horaires et le volume des échanges. Ces indices peuvent suffire à déduire qui communique avec qui.

Le serveur relais minimal vise une mémoire résidente **très inférieure à 1 Mo** au repos. Lors d’un essai sous Windows x64, le processus a demandé à Windows de libérer des pages avant de se mettre en attente. Nous avons alors mesuré environ 0,20 Mo de mémoire résidente et 0,90 Mo de mémoire privée engagée. Ces chiffres concernent ce seul essai.

### Pour éviter la saisie, privilégier la photo hors ligne

Une fois l’appareil complètement déconnecté, écrivez sur papier et photographiez la note, ou photographiez directement ce que vous souhaitez transmettre. L’application de prise de vue prévue à cet effet évitera la photothèque et la synchronisation en ligne. Elle supprimera les [données de localisation][photo] et les autres métadonnées superflues, puis chiffrera et authentifiera la photo sur place. **Seule la photo chiffrée sera transférée vers un appareil connecté pour l’envoi.**

Cette méthode évite le clavier. L’écriture et l’arrière-plan peuvent toutefois vous identifier, et la reconnaissance optique de caractères peut lire l’image déchiffrée. Avec un masque jetable, une photo de 2 Mo nécessite au moins 2 Mo de clé à usage unique.

[↑ Haut de page](#absolutesecurechat)

---

<a name="ru"></a>

## Кто видит ваше сообщение ещё до того, как вы нажмёте «Отправить»?

Экранная клавиатура может получить всю фразу раньше, чем адресат увидит первую букву. После прочтения копия сообщения может остаться в истории прокрутки терминала. **AbsoluteSecureChat** — проект мессенджера с открытым исходным кодом. Мы хотим защитить сообщение с момента выбора первой буквы и до исчезновения текста с экрана получателя.

> **Доступна экспериментальная версия для Windows x64.** [Руководство на китайском](docs/Windows.md). Приложение не сохраняет на диске ключи сеанса и историю переписки. Восстановить сеанс после выхода, сбоя или отключения питания невозможно. Ниже также описаны планы для других платформ. Абсолютная безопасность остаётся нашей целью. Независимого аудита протокола ещё не было. Не используйте проект для связи в условиях высокого риска.

Развитие больших языковых моделей и других технологий ИИ заставляет нас рассмотреть крайний сценарий. Что останется от тайны переписки, если государство, крупная организация или компания сможет в реальном времени отслеживать и анализировать общение целой страны, а разработчики клавиатур тоже примут в этом участие?

Замысел → Устройство ввода → **Программа ввода → Мессенджер → Сеть доставки → Получатель**

Защита начинается с программы ввода. Мы предполагаем, что наблюдатель знает весь исходный код, протоколы и правила перемешивания, может записывать, повторно передавать и изменять сетевой трафик. При этом приходится доверять компонентам обоих устройств, которые работают с открытым текстом и ключами. Если оборудование или ОС скомпрометированы либо на записи одновременно видны раскладка и движения пальцев, ввод можно восстановить. [У сквозного шифрования есть границы][limits].

### Когда виден открытый текст

1. **При выборе клавиши** клиент сам определит символ по позиции, которую пользователь выбрал касанием, мышью или стрелками. В первой версии будет собственная виртуальная клавиатура со встроенным вводом только на английском языке. Текст не попадёт в сторонние программы ввода. После каждого выбора буквы и символы будут случайно менять расположение. Звука и вибрации не будет.
2. **Во время набора** текст будет виден в реальном времени только в области предварительного просмотра на клавиатуре. При каждом запуске клиент будет заново комбинировать несколько общедоступных схем кодирования с помощью криптографически стойкого генератора случайных чисел. Правила и случайные параметры будут меняться после каждого выбора, чтобы по прошлым нажатиям было трудно предсказать следующее соответствие. Например, временный код для `abd` может занимать 88 бит, а в следующий раз изменятся и длина, и значение. За шифрование сообщения отвечает отдельный механизм.
3. **После подтверждения** клиент немедленно зашифрует сообщение на устройстве и очистит область просмотра. Отправитель уже не сможет перечитать текст. Сам шифротекст тоже не попадёт на экран. Останутся только случайные знаки, например `?+%` или `#~!+&` для `abd`. Их число иногда совпадёт с длиной ввода, иногда будет отличаться.
4. **При открытии** клиент получателя проверит подлинность сообщения и расшифрует его согласованным способом. Прочитать сообщение можно будет за один непрерывный сеанс. При закрытии окна, потере фокуса, блокировке экрана, переходе в фон или другом обнаруженном прерывании текст немедленно скроется. Останется только зашифрованная версия. Даже после сбоя или перезапуска продолжить просмотр будет нельзя. Получатель всё же может [сфотографировать экран][capture].

### Нативные сборки и единые требования для всех архитектур

Цель проекта — нативная компиляция и запуск на **Windows, Linux, Android и системах на его основе, а также macOS**. Низкоуровневое ядро обойдётся без графического интерфейса и лишних зависимостей. Например, клиенты под x86-64 и ARM64 должны расшифровывать сообщения друг друга, отклонять одно и то же изменённое сообщение и соблюдать одинаковые правила однократного просмотра.

В терминале клавиатуру можно представить в виде сетки символов. Стрелки перемещают курсор, а Enter выбирает символ. Так текст не попадёт в командную строку и историю команд. Главная сложность — управлять отображением ввода, историей прокрутки и содержимым экрана при потере фокуса. Если терминал этого не позволяет, за ввод и отображение будет отвечать минимальный нативный интерфейс. На мобильных устройствах нужно также учитывать касания, блокировку экрана и смену приложений. Для съёмки предусмотрено отдельное приложение, чтобы ядру не требовались библиотеки для работы с камерой.

### Что, если все классические криптосистемы уже взломаны?

Мы учитываем этот крайний сценарий при проектировании. По умолчанию планируем сочетать постквантовые механизмы установления ключей и аутентификации собеседников со сквозным шифрованием с проверкой подлинности. Среди кандидатов — [стандартизованные NIST][pqc] алгоритмы ML-KEM для инкапсуляции ключей и ML-DSA для цифровой подписи. Если взломан сам шифр сообщения, постквантовый обмен ключами не спасёт содержимое. Нужно предусмотреть и замену нынешних постквантовых алгоритмов на случай, если они тоже станут уязвимы.

**Отдельный приоритет — [одноразовый блокнот (One-Time Pad)][otp].** Стороны должны заранее безопасно обменяться секретным ключом и хранить его в тайне. Ключ должен быть истинно случайным, равномерно распределённым, независимым от сообщения и не короче него. Каждый бит разрешено использовать только один раз, даже после сбоя. При этих условиях для сообщений заданной длины шифротекст не раскрывает ничего о содержимом. Для проверки подлинности нужен отдельный механизм. Длина и время передачи могут остаться видимыми.

Мы планируем опубликовать интерфейсы и примеры тестов, чтобы пользователи могли писать собственные правила ввода и алгоритмы шифрования, оформлять их в виде модулей и включать в свои сборки. Правила ввода могут оставаться локальными. Для собственного алгоритма шифрования обе стороны должны явно выбрать одну и ту же версию. Непроверенные реализации будут отключены по умолчанию.

### Как доставить зашифрованное сообщение

| Способ | Предлагаемый механизм | Открытый проект |
| --- | --- | --- |
| Полная децентрализация | Устройства синхронизируются напрямую через Bluetooth или локальную сеть Wi-Fi без центрального сервера. | [Briar][briar] |
| Скрытая связь через посредника | Получатель создаёт однонаправленную очередь. Отправка и получение возможны в разное время с минимумом идентификаторов, по которым можно связать участников. | [SimpleX SMP][smp] |
| Широковещательная рассылка | Узлы распространяют шифротекст по темам. Прочитать сообщение смогут только обладатели нужных ключей. | [libp2p GossipSub][gossip] |
| Преодоление NAT (hole punching) | Узлы согласуют попытку прямого соединения через действующий ретранслятор и при успехе переходят на прямую связь. | [libp2p DCUtR][dcutr] |
| Ретрансляция | Соединения клиента с сервером (`C-S`) позволяют использовать один узел (`C-S-C`) или цепочку (`C-S-S-...-C`). | [Circuit Relay v2][relay], [два узла SimpleX][smp] |

Мы изучаем эти проекты при разработке. От маршрута зависит, какие узлы видят адреса, время и объём трафика. По этим данным наблюдатель всё ещё может установить, кто с кем общается.

Наша цель для минимального сервера ретрансляции в состоянии покоя — **значительно меньше 1 МБ** резидентной памяти. В одном тесте на Windows x64 перед переходом в режим ожидания процесс запросил освобождение резидентных страниц. После этого размер рабочего набора составил около 0,20 МБ, а объём выделенной частной памяти — около 0,90 МБ. Эти цифры относятся только к данному замеру.

### Как обойтись без клавиатуры с помощью офлайн-съёмки

Полностью отключите устройство от сети. Напишите сообщение на бумаге и сфотографируйте его или снимите то, что хотите показать. Мы планируем отдельное приложение для съёмки без сохранения снимков в галерее и синхронизации с облаком. Оно удалит [данные о местоположении][photo] и другие лишние метаданные, затем зашифрует снимок и добавит данные для проверки подлинности прямо на устройстве. **На подключённое к сети устройство для отправки передаётся только зашифрованная фотография.**

На снимке автора могут выдать почерк и детали фона. После расшифровки текст на фотографии можно распознать автоматически. Для снимка размером 2 МБ потребуется не менее 2 МБ неиспользованного ключа из одноразового блокнота.

[↑ К началу](#absolutesecurechat)

[limits]: https://ssd.eff.org/module/what-should-i-know-about-encryption
[capture]: https://support.signal.org/hc/en-us/articles/360007320771-Set-and-manage-disappearing-messages
[pqc]: https://csrc.nist.gov/news/2024/postquantum-cryptography-fips-approved
[otp]: https://cs.bc.edu/straubin/crypto2017/Lecture3.pdf
[briar]: https://briarproject.org/how-it-works/
[smp]: https://github.com/simplex-chat/simplexmq/blob/stable/protocol/overview-tjr.md
[gossip]: https://github.com/libp2p/specs/blob/master/pubsub/gossipsub/gossipsub-v1.0.md
[dcutr]: https://github.com/libp2p/specs/blob/master/relay/DCUtR.md
[relay]: https://github.com/libp2p/specs/blob/master/relay/circuit-v2.md
[photo]: https://support.apple.com/guide/personal-safety/manage-location-metadata-in-photos-ips0d7a5df82/web
