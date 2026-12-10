# 08_10 ソース対応設計

## 1. 目的・対象範囲

### 1.1 目的

本書では、08_01～08_09で定義したプログラム設計と、C++ソースファイルの対応関係を定義する。

実装時に、以下が分かることを目的とする。

- どのファイルに処理を実装するか
- 各ファイルが何を担当するか
- 各クラスとプロセスの責務
- 設計内容を確認する際に参照する設計書

本書は新しい機能仕様を定義するものではなく、既存のプログラム設計とソースファイルを対応付けるものである。

### 1.2 対象範囲

対象はRaspberry Pi 4B上で動作する以下のC++プログラムとする。

- Sensor Process
- Communication Process
- Dht11Sensor
- SensorDataMessageQueue
- CloudflareClient
- SensorData

Cloudflare Worker、Cloudflare D1、ブラウザ側の実装は対象外とする。

---

## 2. プロジェクトのファイル構成

### 2.1 ソースファイル構成

```text
Raspberry_Pi_4B_Edge_IoT_System/
│
├── include/
│   ├── common/
│   │   └── SensorData.h
│   │
│   ├── sensor/
│   │   └── Dht11Sensor.h
│   │
│   ├── ipc/
│   │   └── SensorDataMessageQueue.h
│   │
│   └── communication/
│       └── CloudflareClient.h
│
├── src/
│   ├── sensor/
│   │   ├── main.cpp
│   │   └── Dht11Sensor.cpp
│   │
│   ├── ipc/
│   │   └── SensorDataMessageQueue.cpp
│   │
│   └── communication/
│       ├── main.cpp
│       └── CloudflareClient.cpp
│
├── config/
│   └── communication.env.example
│
├── systemd/
│   ├── sensor-process.service
│   └── communication-process.service
│
└── CMakeLists.txt
```

### 2.2 ファイルの種類

| ディレクトリ・ファイル | 役割 |
|---|---|
| `include/` | ヘッダファイルを格納する |
| `src/` | C++の実装ファイルを格納する |
| `config/` | 設定ファイルのサンプルを格納する |
| `systemd/` | systemdサービス定義を格納する |
| `CMakeLists.txt` | ビルド対象とライブラリを定義する |

### 2.3 ヘッダとcppの対応

クラスの宣言と実装は、原則として以下のように分ける。

| ヘッダ | 実装 |
|---|---|
| `include/sensor/Dht11Sensor.h` | `src/sensor/Dht11Sensor.cpp` |
| `include/ipc/SensorDataMessageQueue.h` | `src/ipc/SensorDataMessageQueue.cpp` |
| `include/communication/CloudflareClient.h` | `src/communication/CloudflareClient.cpp` |

`SensorData.h`は共通データ構造の定義であり、対応するcppファイルは作成しない。

---

## 3. 各ソースファイルの役割

### 3.1 SensorData.h

**ファイル：** `include/common/SensorData.h`

Sensor ProcessとCommunication Processの間で受け渡すデータ構造を定義する。

構成するメンバーは以下の4項目とする。

| メンバー | 型 | 内容 |
|---|---|---|
| `temperature` | `double` | 温度 |
| `humidity` | `double` | 湿度 |
| `timestamp` | `std::int64_t` | UTC基準のUnix時間（秒） |
| `data_id` | `std::uint64_t` | センサデータ識別ID |

センサ読み取りやQueue送受信などの処理は実装しない。

詳細は `08_03_data_design.md` を参照する。

### 3.2 Dht11Sensor.h / Dht11Sensor.cpp

**ヘッダ：** `include/sensor/Dht11Sensor.h`

**実装：** `src/sensor/Dht11Sensor.cpp`

DHT11のGPIO制御と温度・湿度の読み取りを担当する。

主な処理は以下とする。

- GPIOの初期化
- GPIOの入出力設定
- DHT11への読み取り要求
- 40bitデータの取得
- チェックサム確認
- 温度・湿度の取得
- GPIOリソースの解放

Message Queueへの送信、data_id生成、timestamp管理、HTTPS通信、通信リトライは担当しない。

詳細は `08_04_sensor.md` を参照する。

### 3.3 SensorDataMessageQueue.h / SensorDataMessageQueue.cpp

**ヘッダ：** `include/ipc/SensorDataMessageQueue.h`

**実装：** `src/ipc/SensorDataMessageQueue.cpp`

POSIX Message Queueの操作を担当する。

主な処理は以下とする。

- Queueの作成またはオープン
- SensorDataの送信
- SensorDataの受信
- Queueのクローズ
- 必要に応じたQueueの削除

Queue名は以下とする。

```text
/raspberry_pi_edge_iot_sensor_data
```

Queueの最大メッセージ数は100、メッセージサイズは `sizeof(SensorData)` とする。

通常のプロセス終了時には `mq_close()` を行い、`mq_unlink()` は行わない。

Queueの作成・オープンの役割分担は以下とする。

- Sensor Process：Queueを作成またはオープンする
- Communication Process：既存のQueueをオープンする

詳細は `08_05_ipc.md` を参照する。

### 3.4 Sensor Process main.cpp

**ファイル：** `src/sensor/main.cpp`

Sensor Process全体の処理制御を担当する。

主な処理は以下とする。

- シグナル処理の初期化
- Dht11Sensorの初期化
- SensorDataMessageQueueの初期化
- センサ読み取り処理の周期制御
- SensorDataの生成
- data_idの管理
- timestampの設定
- Queueへの送信
- エラー処理
- 終了処理

DHT11のGPIO操作そのものはDht11Sensorに任せる。

### 3.5 CloudflareClient.h / CloudflareClient.cpp

**ヘッダ：** `include/communication/CloudflareClient.h`

**実装：** `src/communication/CloudflareClient.cpp`

Cloudflare WorkerとのHTTPS通信を担当する。

主な処理は以下とする。

- Worker URLとShared Secretの保持
- libcurlの初期化
- SensorDataからJSONへの変換
- HTTPヘッダの設定
- HTTPS POST
- HTTPステータスコードの取得
- 通信結果とリトライ対象かどうかの判定
- 通信リソースの解放

Message Queueの受信、リトライ回数管理、リトライ待機、プロセス全体の制御は担当しない。

詳細は `08_06_communication.md` および `08_07_cloudflare_client.md` を参照する。

### 3.6 Communication Process main.cpp

**ファイル：** `src/communication/main.cpp`

Communication Process全体の処理制御を担当する。

主な処理は以下とする。

- シグナル処理の初期化
- 環境変数の取得
- SensorDataMessageQueueの初期化
- CloudflareClientの初期化
- QueueからのSensorData受信
- CloudflareClientへの送信指示
- HTTP通信結果の確認
- リトライ回数と待機時間の管理
- エラー処理
- 終了処理

JSON生成やHTTP通信そのものはCloudflareClientに任せる。

---

## 4. クラス・プロセス間の処理分担

### 4.1 Sensor Process

```text
src/sensor/main.cpp
       │
       ├── Dht11Sensor
       │      └── DHT11読み取り
       │
       ├── SensorData生成
       │      ├── temperature
       │      ├── humidity
       │      ├── timestamp
       │      └── data_id
       │
       └── SensorDataMessageQueue
              └── Queue送信
```

Sensor Processはセンサデータを取得し、SensorDataを生成してQueueへ送信する。

### 4.2 Communication Process

```text
src/communication/main.cpp
       │
       ├── SensorDataMessageQueue
       │      └── Queue受信
       │
       └── CloudflareClient
              ├── JSON生成
              ├── HTTPS POST
              └── 通信結果取得

       main.cpp
          └── リトライ制御
```

Communication ProcessはQueueからデータを受信し、Cloudflare Workerへ送信する。

### 4.3 処理の実装場所

| 処理 | 実装場所 |
|---|---|
| GPIO初期化・解放 | `Dht11Sensor.cpp` |
| DHT11読み取り | `Dht11Sensor.cpp` |
| SensorData生成 | `sensor/main.cpp` |
| data_id管理 | `sensor/main.cpp` |
| timestamp取得 | `sensor/main.cpp` |
| Queue送信・受信 | `SensorDataMessageQueue.cpp` |
| JSON生成 | `CloudflareClient.cpp` |
| HTTPS通信 | `CloudflareClient.cpp` |
| HTTP結果の判定 | `CloudflareClient.cpp` |
| リトライ回数管理 | `communication/main.cpp` |
| リトライ待機 | `communication/main.cpp` |
| プロセス終了制御 | 各 `main.cpp` |

---

## 5. データの受け渡しと変換

### 5.1 データの流れ

```text
DHT11
  │
  ▼
Dht11Sensor
  │ temperature / humidity
  ▼
sensor/main.cpp
  │
  │ SensorData生成
  ▼
SensorDataMessageQueue
  │
  ▼
communication/main.cpp
  │
  ▼
CloudflareClient
  │
  │ JSON変換
  ▼
Cloudflare Worker
  │
  ▼
Cloudflare D1
```

### 5.2 SensorDataの取り扱い

SensorDataの各項目はSensor Processで設定する。

Communication Process以降では、以下の項目を変更しない。

- `temperature`
- `humidity`
- `timestamp`
- `data_id`

CloudflareClientではSensorDataをJSONに変換するが、元のSensorDataの値は変更しない。

### 5.3 JSONとD1の対応

Cloudflare Workerへ送信するJSONは以下の項目を持つ。

```json
{
  "data_id": 1,
  "temperature": 25.4,
  "humidity": 60.0,
  "timestamp": 1750000000
}
```

D1では以下のカラムに対応させる。

| JSON | D1 |
|---|---|
| `data_id` | `data_id` |
| `temperature` | `temperature` |
| `humidity` | `humidity` |
| `timestamp` | `timestamp` |

D1側の `id` はD1で管理する。

データの一意性は、08_03で確定した複合キー `(data_id, timestamp)` を基準とする。`data_id` 単独のUNIQUE制約にはしない。

### 5.4 data_idとtimestamp

`data_id`と`timestamp`はSensor Processで設定する。

Communication ProcessおよびCloudflareClientでは、新しい値を生成したり、受信した値を書き換えたりしない。

通信リトライ時にも同じSensorDataを使用する。

---

## 6. エラー処理・リトライの実装場所

### 6.1 Sensor Process

| エラー | 主な処理場所 |
|---|---|
| DHT11初期化失敗 | `Dht11Sensor.cpp` / `sensor/main.cpp` |
| DHT11読み取り失敗 | `Dht11Sensor.cpp` / `sensor/main.cpp` |
| Queue初期化失敗 | `sensor/main.cpp` |
| Queue送信失敗 | `SensorDataMessageQueue.cpp` / `sensor/main.cpp` |
| シグナルによる終了 | `sensor/main.cpp` |

DHT11読み取りの再試行はSensor Process側で制御する。

### 6.2 Communication Process

| エラー | 主な処理場所 |
|---|---|
| 環境変数の不足 | `communication/main.cpp` |
| Queue初期化失敗 | `communication/main.cpp` |
| Queue受信エラー | `SensorDataMessageQueue.cpp` / `communication/main.cpp` |
| HTTPS通信エラー | `CloudflareClient.cpp` |
| HTTPステータス判定 | `CloudflareClient.cpp` |
| 通信リトライ | `communication/main.cpp` |
| シグナルによる終了 | `communication/main.cpp` |

HTTP通信のリトライ回数と待機時間はCommunication Process側で管理する。

### 6.3 リトライの基本方針

Communication Processでは、初回送信後にリトライ対象のエラーが発生した場合、最大3回の再試行を行う。

待機時間は以下とする。

| 試行 | 待機時間 |
|---|---:|
| 初回失敗後 | 1秒 |
| 2回目失敗後 | 2秒 |
| 3回目失敗後 | 4秒 |

リトライ時は同じSensorDataを使用する。

すべての送信に失敗した場合、そのデータは破棄し、次のデータの処理へ進む。ローカルファイルへの永続保存は行わない。

詳細は `08_08_error_retry.md` を参照する。

---

## 7. 設定ファイル・ビルド・サービスとの対応

### 7.1 環境変数

Communication Processでは、以下の環境変数を使用する。

| 環境変数 | 用途 |
|---|---|
| `CLOUDFLARE_WORKER_URL` | Cloudflare WorkerのURL |
| `CLOUDFLARE_SHARED_SECRET` | Worker認証用Shared Secret |

実際の環境変数ファイルは以下に配置する。

```text
/etc/raspberry-pi-edge-iot/communication.env
```

Git管理対象には実際の秘密情報を含めない。

リポジトリにはサンプルとして以下を配置する。

```text
config/communication.env.example
```

### 7.2 systemd

Sensor Processのサービス定義：

```text
systemd/sensor-process.service
```

実行ファイル：

```text
/usr/local/bin/sensor-process
```

Communication Processのサービス定義：

```text
systemd/communication-process.service
```

実行ファイル：

```text
/usr/local/bin/communication-process
```

両プロセスはsystemdから起動・停止・再起動を管理する。

プロセス停止順序は、Sensor Processを先に停止し、その後Communication Processを停止する方針とする。実際のsystemd依存関係による停止順序は、サービス定義側で確認・設定する。

### 7.3 CMakeLists.txt

ビルド設定は以下で管理する。

```text
CMakeLists.txt
```

使用するC++規格はC++17とする。

実行ファイルとソースファイルの対応は以下とする。

**Sensor Process**

```text
sensor-process
├── src/sensor/main.cpp
├── src/sensor/Dht11Sensor.cpp
└── src/ipc/SensorDataMessageQueue.cpp
```

リンクするライブラリ：

```text
lgpio
rt
```

**Communication Process**

```text
communication-process
├── src/communication/main.cpp
├── src/communication/CloudflareClient.cpp
└── src/ipc/SensorDataMessageQueue.cpp
```

リンクするライブラリ：

```text
CURL::libcurl
rt
```

ビルドには以下のコマンドを使用する。

```bash
cmake -S . -B build
cmake --build build
```

### 7.4 実装レビューで確認した不一致と対応状況

現行ソースと承認済み設計の対応を確認した結果、過去に確認された以下の不一致は修正済みである。

| 項目 | 承認済み設計 | 現在の実装状況 |
|---|---|---|
| Communication ProcessのQueue初期化 | 既存Queueのみオープン | Queueを作成せず、既存Queueをオープンする |
| Queue未作成時の再試行 | ENOENTの場合に再試行 | ENOENTの場合は1秒間隔で再試行する |
| systemdの停止順序 | Sensor Processを先に停止 | サービス間の依存関係によりSensor Processが先に停止する |

これらの項目について、現時点で確認できる範囲では、承認済み設計と実装の不一致は解消している。

今後の変更時も、設計変更の承認を得ずに実装側の都合で設計内容を変更してはならない。

---

## 8. プログラム設計書との対応・実装への移行

### 8.1 設計書とソースファイルの対応

| プログラム設計書 | 主な対象ソース |
|---|---|
| `08_01_system_overview.md` | 全ソースファイル |
| `08_02_file_structure.md` | プロジェクト全体のファイル構成 |
| `08_03_data_design.md` | `include/common/SensorData.h`、関連する全処理 |
| `08_04_sensor.md` | `Dht11Sensor.h/.cpp`、`sensor/main.cpp` |
| `08_05_ipc.md` | `SensorDataMessageQueue.h/.cpp` |
| `08_06_communication.md` | `communication/main.cpp`、`CloudflareClient.h/.cpp` |
| `08_07_cloudflare_client.md` | `CloudflareClient.h/.cpp` |
| `08_08_error_retry.md` | 各 `main.cpp`、Queueクラス、CloudflareClient |
| `08_09_process_flow.md` | 各 `main.cpp`、Queueクラス、CloudflareClient |
| `08_10_source_mapping.md` | 上記すべての対応関係 |

### 8.2 実装時の基本ルール

実装では以下を基本とする。

1. 各ファイルの責務を守る。
2. クラスの宣言はヘッダ、処理の実装はcppに記述する。
3. プロセス全体の処理順序は各main.cppで管理する。
4. センサ制御、Queue操作、HTTPS通信はそれぞれのクラスに分離する。
5. SensorDataの値は、Sensor Processで生成した後に変更しない。
6. 設計にない機能や処理を追加する場合は、先に設計内容を確認する。
7. 設計と実装に不一致がある場合は、実装を設計に合わせるか、設計変更の承認を得る。

### 8.3 実装への移行順序

実装は依存関係を考慮し、以下の順序を基本とする。

```text
1. SensorData.h
       ↓
2. SensorDataMessageQueue.h / .cpp
       ↓
3. Dht11Sensor.h / .cpp
       ↓
4. CloudflareClient.h / .cpp
       ↓
5. sensor/main.cpp
       ↓
6. communication/main.cpp
       ↓
7. CMakeLists.txt
       ↓
8. ビルド・動作確認
```

各段階でコンパイルや単体確認を行い、問題を切り分けながら進める。

### 8.4 実装開始前の確認事項

- [ ] 08_01～08_09のプログラム設計が確定している
- [ ] SensorDataの構造と各項目の意味が確定している
- [ ] Message Queueの作成・オープン・送受信仕様が確定している
- [ ] DHT11の読み取り処理が定義されている
- [ ] Cloudflare通信の仕様が定義されている
- [ ] エラー処理とリトライ仕様が定義されている
- [ ] 各ソースファイルの責務が明確になっている
- [ ] CMakeのビルド対象とリンクライブラリが定義されている
- [ ] systemdの起動・停止方針が確認されている
- [ ] 現行ソースと承認済み設計の不一致が確認され、未解決事項が明確になっている

以上を確認した上で、C++実装へ移行する。

