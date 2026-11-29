# 08_02 プログラム設計：ファイル構成

## 1. 目的・対象範囲

本書では、Raspberry Pi 4B Edge IoT SystemのC++プログラムにおけるファイル構成を定義する。

実装時に以下を判断できることを目的とする。

- 作成するファイルと配置場所
- 各ファイルの責任範囲
- ヘッダファイルとcppファイルの対応関係
- 2つの実行ファイルの構成
- CMakeによるビルド対象とリンクライブラリ
- 設定ファイルおよびsystemdサービスファイルの役割

本書ではファイル構成と責任分担を定義する。

各クラスのメンバ変数、関数の引数・戻り値、具体的な処理手順は、それぞれの詳細設計書で定義する。

---

## 2. プロジェクト全体のファイル構成

プログラムの基本構成を以下とする。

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
├── CMakeLists.txt
│
└── docs/
    └── ...
```

### 2.1 ディレクトリの役割

| ディレクトリ | 役割 |
|---|---|
| `include/` | ヘッダファイルを配置する |
| `src/` | C++の実装ファイルを配置する |
| `config/` | 設定ファイルの記述例を配置する |
| `systemd/` | systemdサービス定義を配置する |
| `docs/` | 要件・設計・検証関連の文書を配置する |

### 2.2 ファイル構成の基本方針

- クラスや構造体の宣言はヘッダファイルに記述する。
- クラスのメンバ関数の実装は対応するcppファイルに記述する。
- `main.cpp` は各プロセスのエントリーポイントとする。
- Sensor ProcessとCommunication Processは別々の実行ファイルとしてビルドする。
- 両プロセスで共通して使用するデータ構造とIPC処理は共通ファイルに配置する。

---

## 3. ヘッダファイルの構成と役割

ヘッダファイルは `include/` 以下に配置する。

### 3.1 SensorData.h

**ファイル**

```text
include/common/SensorData.h
```

**役割**

Sensor ProcessとCommunication Processで共通して使用するデータ構造 `SensorData` を定義する。

**定義するデータ**

| メンバ | 型 | 内容 |
|---|---|---|
| `temperature` | `double` | 温度 |
| `humidity` | `double` | 湿度 |
| `timestamp` | `std::int64_t` | センサデータ取得時刻 |
| `data_id` | `std::uint64_t` | センサデータ識別子 |

**責任範囲**

- SensorDataのメンバ定義
- 両プロセスから参照するデータ形式の統一

SensorDataの生成や取得、通信処理は担当しない。

**対応するcppファイル**

作成しない。データ構造の定義のみとする。

具体的な型、値の意味、生成規則は `08_03_data_design.md` で定義する。

### 3.2 Dht11Sensor.h

**ファイル**

```text
include/sensor/Dht11Sensor.h
```

**役割**

DHT11センサを操作する `Dht11Sensor` クラスを宣言する。

**責任範囲**

- GPIO関連リソースの管理
- DHT11との通信
- 温度・湿度の取得
- センサ読み取り結果の返却

センサ取得周期や取得失敗後の継続判断は担当しない。これらはSensor Process側で扱う。

**対応するcppファイル**

```text
src/sensor/Dht11Sensor.cpp
```

クラスのメンバ変数、関数、GPIO操作の詳細は `08_04_sensor.md` で定義する。

### 3.3 SensorDataMessageQueue.h

**ファイル**

```text
include/ipc/SensorDataMessageQueue.h
```

**役割**

POSIX Message Queueを操作する `SensorDataMessageQueue` クラスを宣言する。

**責任範囲**

- Message Queueのオープン
- SensorDataの送信
- SensorDataの受信
- Message Queueハンドルの管理
- Message Queueのクローズ

Sensor ProcessとCommunication Processの両方から使用する。

**対応するcppファイル**

```text
src/ipc/SensorDataMessageQueue.cpp
```

Queue名、属性、オープン方式、関数仕様、エラー処理は `08_05_ipc.md` で定義する。

### 3.4 CloudflareClient.h

**ファイル**

```text
include/communication/CloudflareClient.h
```

**役割**

Cloudflare WorkerとのHTTPS通信を行う `CloudflareClient` クラスを宣言する。

**責任範囲**

- HTTP通信の実行
- SensorDataのJSON変換
- HTTPヘッダの設定
- HTTPS POST
- HTTPステータスの取得
- 通信結果の返却
- 通信関連リソースの管理

通信失敗時の再送回数や再送待ち時間の判断は担当しない。リトライ制御はCommunication Process側で行う。

**対応するcppファイル**

```text
src/communication/CloudflareClient.cpp
```

クラスのメンバ変数、関数、libcurlの使用方法、HTTP通信処理は `08_07_cloudflare_client.md` で定義する。

---

## 4. cppファイルの構成と役割

cppファイルは `src/` 以下に配置する。

### 4.1 sensor/main.cpp

**ファイル**

```text
src/sensor/main.cpp
```

**役割**

Sensor Processのエントリーポイントと、プロセス全体の処理制御を担当する。

**責任範囲**

1. Sensor Processの初期化
2. Dht11Sensorの生成と初期化
3. SensorDataMessageQueueの生成と初期化
4. センサ取得周期の制御
5. DHT11からのデータ取得依頼
6. SensorDataの生成
7. `data_id` と `timestamp` の設定
8. Message Queueへの送信
9. エラー発生時の処理判断
10. 終了処理

**処理の流れ**

```text
Sensor Process起動
        ↓
必要なオブジェクトの生成
        ↓
初期化
        ↓
メインループ
        ↓
DHT11読み取り
        ↓
SensorData生成
        ↓
data_id・timestamp設定
        ↓
Message Queue送信
        ↓
次の取得周期へ
```

**main.cppに記述しない処理**

- GPIOの直接操作
- DHT11の通信手順
- POSIX Message Queueのシステムコール
- HTTPS通信
- JSON生成

これらは専用クラスに分離する。

### 4.2 Dht11Sensor.cpp

**ファイル**

```text
src/sensor/Dht11Sensor.cpp
```

**役割**

`Dht11Sensor.h` で宣言したクラスを実装する。

**責任範囲**

- GPIOチップのオープン
- GPIOの使用準備
- DHT11との通信
- 温度・湿度データの取得
- 読み取り結果の返却
- GPIO関連リソースの解放

センサ取得周期や、読み取り失敗後にプロセスを継続するかどうかは判断しない。

### 4.3 SensorDataMessageQueue.cpp

**ファイル**

```text
src/ipc/SensorDataMessageQueue.cpp
```

**役割**

`SensorDataMessageQueue.h` で宣言したクラスを実装する。

**責任範囲**

- POSIX Message Queue APIの呼び出し
- Queueのオープン
- QueueへのSensorData送信
- QueueからのSensorData受信
- Queue関連エラーの取得
- Queueハンドルのクローズ

Sensor ProcessとCommunication Processの両方から使用する。

プロセスごとのQueueオープン条件や、送受信失敗後の処理判断は、それぞれのmain.cpp側で行う。

### 4.4 communication/main.cpp

**ファイル**

```text
src/communication/main.cpp
```

**役割**

Communication Processのエントリーポイントと、通信処理全体の制御を担当する。

**責任範囲**

1. Communication Processの初期化
2. 環境変数からの通信設定取得
3. SensorDataMessageQueueの生成と初期化
4. CloudflareClientの生成と初期化
5. Message QueueからのSensorData受信
6. CloudflareClientへの送信依頼
7. 通信結果の確認
8. リトライ要否の判断と実行
9. エラー発生時の処理判断
10. 終了処理

**処理の流れ**

```text
Communication Process起動
        ↓
環境変数読み込み
        ↓
必要なオブジェクトの生成
        ↓
初期化
        ↓
メインループ
        ↓
Message Queueから受信
        ↓
CloudflareClientで送信
        ↓
通信結果確認
        ↓
必要に応じてリトライ
        ↓
次のSensorData受信
```

**main.cppに記述しない処理**

- POSIX Message Queueのシステムコール
- JSON文字列の生成処理
- libcurlの詳細操作
- HTTPS接続処理

これらは専用クラスに分離する。

### 4.5 CloudflareClient.cpp

**ファイル**

```text
src/communication/CloudflareClient.cpp
```

**役割**

`CloudflareClient.h` で宣言したクラスを実装する。

**責任範囲**

- libcurlを使用したHTTP通信
- HTTPリクエストの生成
- SensorDataのJSON変換
- HTTPヘッダの設定
- HTTPS POSTの実行
- HTTPステータスの取得
- 通信エラー情報の取得
- 通信結果の返却
- libcurl関連リソースの解放

通信結果を呼び出し元へ返却する。リトライ回数や、次のSensorDataへ進むかどうかは判断しない。

---

## 5. main.cppと各クラスの責任分担

2つのプロセスは、それぞれmain.cppが全体の処理順序を制御し、専用クラスが個別機能を実行する。

### 5.1 Sensor Process

```text
sensor/main.cpp
    │
    ├── Dht11Sensor
    │       └── GPIO制御・DHT11読み取り
    │
    └── SensorDataMessageQueue
            └── SensorData送信
```

| 処理 | 担当 |
|---|---|
| センサ取得周期の制御 | `sensor/main.cpp` |
| DHT11の初期化 | `Dht11Sensor` |
| DHT11の読み取り | `Dht11Sensor` |
| SensorDataの生成 | `sensor/main.cpp` |
| `data_id` の設定 | `sensor/main.cpp` |
| `timestamp` の設定 | `sensor/main.cpp` |
| Queueへの送信 | `SensorDataMessageQueue` |
| 送信失敗後の継続判断 | `sensor/main.cpp` |

### 5.2 Communication Process

```text
communication/main.cpp
    │
    ├── SensorDataMessageQueue
    │       └── SensorData受信
    │
    └── CloudflareClient
            └── JSON変換・HTTPS POST
```

| 処理 | 担当 |
|---|---|
| 環境変数の取得 | `communication/main.cpp` |
| Queueからの受信 | `SensorDataMessageQueue` |
| HTTP送信の依頼 | `communication/main.cpp` |
| JSON変換 | `CloudflareClient` |
| HTTPS POST | `CloudflareClient` |
| HTTPステータスの取得 | `CloudflareClient` |
| 通信結果の判断 | `communication/main.cpp` |
| リトライ制御 | `communication/main.cpp` |

### 5.3 クラスの責任範囲

各クラスは担当する機能を実行し、プロセス全体の制御はmain.cppが担当する。

クラス内部でプロセスを終了させるなど、呼び出し元の処理制御を直接行わない。

具体的なエラー通知方法と戻り値は、各クラスの詳細設計書で定義する。

---

## 6. CMakeLists.txtと実行ファイルの構成

### 6.1 CMakeLists.txt

**ファイル**

```text
CMakeLists.txt
```

**役割**

C++プログラムのビルド設定を定義する。

現在の構成では、以下を設定する。

- CMakeの最低バージョン
- プロジェクト名
- C++標準
- 必要なライブラリの検索
- 実行ファイルごとのソースファイル
- includeディレクトリ
- リンクライブラリ

### 6.2 C++標準

使用するC++標準はC++17とする。

```cmake
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
```

### 6.3 Sensor Processのビルド構成

生成する実行ファイル：

```text
sensor-process
```

コンパイル対象：

```text
src/sensor/main.cpp
src/sensor/Dht11Sensor.cpp
src/ipc/SensorDataMessageQueue.cpp
```

ヘッダ検索先：

```text
include/
```

リンクするライブラリ：

| ライブラリ | 用途 |
|---|---|
| `lgpio` | GPIO制御 |
| `rt` | POSIX Message Queue関連 |

### 6.4 Communication Processのビルド構成

生成する実行ファイル：

```text
communication-process
```

コンパイル対象：

```text
src/communication/main.cpp
src/communication/CloudflareClient.cpp
src/ipc/SensorDataMessageQueue.cpp
```

ヘッダ検索先：

```text
include/
```

リンクするライブラリ：

| ライブラリ | 用途 |
|---|---|
| `CURL::libcurl` | HTTPS通信 |
| `rt` | POSIX Message Queue関連 |

libcurlはCMakeの `find_package(CURL REQUIRED)` で検索する。

### 6.5 実行ファイルとソースの対応

| 実行ファイル | main.cpp | 共通・専用ソース |
|---|---|---|
| `sensor-process` | `src/sensor/main.cpp` | `Dht11Sensor.cpp`、`SensorDataMessageQueue.cpp` |
| `communication-process` | `src/communication/main.cpp` | `CloudflareClient.cpp`、`SensorDataMessageQueue.cpp` |

`SensorDataMessageQueue.cpp` は両方の実行ファイルに含める。

一方の実行ファイルに含まれるソースが、もう一方の実行ファイルにも自動的に含まれるわけではない。CMakeLists.txtでそれぞれ明示する。

### 6.6 ビルド方法

プロジェクトのルートディレクトリで以下を実行する。

```bash
cmake -S . -B build
cmake --build build
```

生成される実行ファイル：

```text
build/sensor-process
build/communication-process
```

---

## 7. 設定ファイル・systemd関連ファイル

### 7.1 communication.env.example

**ファイル**

```text
config/communication.env.example
```

**役割**

Communication Processで使用する環境変数の設定例を提供する。

設定する環境変数：

```text
CLOUDFLARE_WORKER_URL
CLOUDFLARE_SHARED_SECRET
```

このファイルは設定例であり、実際の秘密情報を記述しない。

実際の設定ファイルはRaspberry Pi上の以下のパスに配置する。

```text
/etc/raspberry-pi-edge-iot/communication.env
```

実際の設定ファイルはGit管理対象に含めない。

Communication ProcessはsystemdのEnvironmentFile設定を通じて環境変数を受け取る。

### 7.2 sensor-process.service

**ファイル**

```text
systemd/sensor-process.service
```

**役割**

Sensor Processをsystemdサービスとして起動・監視する。

現在のサービス定義における主な設定は以下とする。

| 項目 | 設定 |
|---|---|
| サービス種別 | `Type=simple` |
| 実行ユーザー | `edgeiot` |
| 実行グループ | `edgeiot` |
| 補助グループ | `gpio` |
| 実行ファイル | `/usr/local/bin/sensor-process` |
| 起動後の再起動 | 異常終了時 |
| 再起動待ち時間 | 5秒 |
| 停止タイムアウト | 10秒 |

Sensor ProcessはGPIOを使用するため、GPIOへのアクセス権限を設定する。

### 7.3 communication-process.service

**ファイル**

```text
systemd/communication-process.service
```

**役割**

Communication Processをsystemdサービスとして起動・監視する。

現在のサービス定義における主な設定は以下とする。

| 項目 | 設定 |
|---|---|
| サービス種別 | `Type=simple` |
| 実行ユーザー | `edgeiot` |
| 実行グループ | `edgeiot` |
| 環境ファイル | `/etc/raspberry-pi-edge-iot/communication.env` |
| 実行ファイル | `/usr/local/bin/communication-process` |
| 起動条件 | `network-online.target` の後 |
| 再起動 | 異常終了時 |
| 再起動待ち時間 | 5秒 |
| 停止タイムアウト | 15秒 |

### 7.4 サービス間の関係

Sensor ProcessとCommunication Processは、それぞれ独立したsystemdサービスとする。

両サービスはPOSIX Message Queueを通じて連携する。

現在のサービス定義では、Communication Processはネットワーク起動後に開始する設定であり、Sensor Processとの直接の起動依存関係は設定していない。

サービス間の起動・停止順序を変更する場合は、systemdの依存関係も合わせて確認する。

---

## 8. ファイル間の依存関係と後続設計との対応

### 8.1 ヘッダファイルとcppファイルの対応

| ヘッダファイル | cppファイル | クラス・構造体 |
|---|---|---|
| `include/common/SensorData.h` | なし | `SensorData` |
| `include/sensor/Dht11Sensor.h` | `src/sensor/Dht11Sensor.cpp` | `Dht11Sensor` |
| `include/ipc/SensorDataMessageQueue.h` | `src/ipc/SensorDataMessageQueue.cpp` | `SensorDataMessageQueue` |
| `include/communication/CloudflareClient.h` | `src/communication/CloudflareClient.cpp` | `CloudflareClient` |

### 8.2 ファイル間の依存関係

```text
                 SensorData.h
                      │
             ┌────────┴────────┐
             │                 │
             ▼                 ▼
       Sensor Process   Communication Process
             │                 │
       ┌─────┴─────┐     ┌─────┴─────┐
       │           │     │           │
       ▼           ▼     ▼           ▼
 Dht11Sensor  SensorData  SensorData  CloudflareClient
              MessageQueue MessageQueue
       │           │         │           │
       ▼           └────┬────┘           ▼
     DHT11              │             HTTPS
                        ▼               │
                 POSIX Message Queue    ▼
                                  Cloudflare Worker
```

### 8.3 後続設計書との対応

| 設計書 | 対象ファイル | 定義する内容 |
|---|---|---|
| `08_03_data_design.md` | `SensorData.h` | データ構造、型、値の意味、生成規則 |
| `08_04_sensor.md` | `Dht11Sensor.h`、`Dht11Sensor.cpp`、`sensor/main.cpp` | センサクラスとSensor Processの処理 |
| `08_05_ipc.md` | `SensorDataMessageQueue.h`、`SensorDataMessageQueue.cpp` | Queueの属性、送受信、エラー処理 |
| `08_06_communication.md` | `communication/main.cpp` | 通信プロセスの処理制御、リトライ判断 |
| `08_07_cloudflare_client.md` | `CloudflareClient.h`、`CloudflareClient.cpp` | HTTP通信、JSON変換、libcurl処理 |
| `08_08_error_retry.md` | 関連するmain.cpp・各クラス | エラー分類、復旧、リトライ方針 |
| `08_09_process_flow.md` | 2つのmain.cpp | プロセス全体の処理フロー |
| `08_10_...` | 関連ファイル | 後続設計書で定義する対象 |

### 8.4 実装時の基本ルール

実装時には、以下を守る。

1. ヘッダファイルの宣言とcppファイルの実装を一致させる。
2. クラスの責任範囲を越える処理を実装しない。
3. Sensor ProcessとCommunication Processの処理を混在させない。
4. 共通データ構造は `SensorData.h` に統一する。
5. 共通IPC処理は `SensorDataMessageQueue` に集約する。
6. CMakeLists.txtのビルド対象と実際のソース構成を一致させる。
7. 設計変更時は、関連する設計書とビルド設定も合わせて更新する。

### 8.5 設計変更時の確認順序

ファイルの追加・削除・移動や責任範囲の変更が必要になった場合は、以下の順序で確認する。

```text
変更理由の確認
      ↓
上位設計との整合性確認
      ↓
プログラム設計の変更
      ↓
ファイル構成の変更
      ↓
CMakeLists.txtの変更
      ↓
ソースコードの変更
      ↓
ビルド確認
      ↓
動作確認
```

設計書とソースコードの不一致を残さないことを基本とする。

---

## まとめ

本システムのC++プログラムは、Sensor ProcessとCommunication Processの2つの実行ファイルで構成する。

```text
Sensor Process
    ├── sensor/main.cpp
    ├── Dht11Sensor
    └── SensorDataMessageQueue

Communication Process
    ├── communication/main.cpp
    ├── CloudflareClient
    └── SensorDataMessageQueue
```

共通データ構造は `SensorData.h` に定義する。

各機能の実装は専用クラスに分離し、プロセス全体の処理制御は各main.cppが担当する。

CMakeLists.txtでは、それぞれの実行ファイルに必要なソースファイルとライブラリを明示する。

本書のファイル構成を基準として、後続の詳細設計書で各ファイルの実装内容を定義する。