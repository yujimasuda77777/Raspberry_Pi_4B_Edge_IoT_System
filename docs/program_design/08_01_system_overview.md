# 08_01 プログラム設計：システム概要

## 1. 目的・対象範囲

本書では、Raspberry Pi 4B Edge IoT SystemのC++プログラム全体の構成と、各プロセス・クラスの責務を定義する。

本書の目的は、上位設計で定義されたソフトウェア構成をC++プログラムに展開し、各機能の実装範囲と責務を明確にすることである。

対象はRaspberry Pi 4B上で動作する以下のプログラムとする。

- Sensor Process
- Communication Process

また、両プロセスから利用する以下のクラスおよびデータ構造を対象とする。

- Dht11Sensor
- SensorDataMessageQueue
- CloudflareClient
- SensorData

Cloudflare WorkerおよびCloudflare D1はRaspberry Pi上のC++プログラムではないため、本書ではC++プログラムとの接続関係のみを扱う。

各クラスの関数仕様、データ形式、エラー処理の詳細は、後続のプログラム設計書で定義する。

## 2. プログラム構成

### 2.1 全体構成

Raspberry Pi上のプログラムは、Sensor ProcessとCommunication Processの2つのプロセスで構成する。

```text
Raspberry Pi 4B
│
├── Sensor Process
│   ├── main.cpp
│   ├── Dht11Sensor
│   └── SensorDataMessageQueue
│
└── Communication Process
    ├── main.cpp
    ├── SensorDataMessageQueue
    └── CloudflareClient
```

各プロセスは独立した実行ファイルとして実装する。

プロセス間のデータ受け渡しにはPOSIX Message Queueを使用する。

### 2.2 Sensor Process

Sensor Processは、DHT11から温度・湿度を取得し、SensorDataを生成してMessage Queueへ送信する。

主な処理は以下のとおり。

1. 必要なリソースと機能を初期化する。
2. DHT11から温度・湿度を取得する。
3. SensorDataを生成する。
4. data_idとtimestampを設定する。
5. Message QueueへSensorDataを送信する。
6. 次のセンサ取得処理を行う。

センサ取得周期の管理はSensor Processが担当する。

Sensor ProcessはCloudflareとの通信を行わない。

### 2.3 Communication Process

Communication Processは、Message QueueからSensorDataを受信し、Cloudflare WorkerへHTTPS POSTする。

主な処理は以下のとおり。

1. 必要なリソースと機能を初期化する。
2. Message QueueからSensorDataを受信する。
3. CloudflareClientへSensorDataを渡す。
4. Cloudflare WorkerへHTTPS POSTする。
5. 通信結果に応じた処理を行う。
6. 次のSensorDataを受信する。

HTTP通信および通信リトライの詳細は、後続の設計書で定義する。

### 2.4 プロセス間のデータの流れ

プログラム全体のデータの流れを以下に示す。

```text
DHT11
  │
  │ 温度・湿度
  ▼
Dht11Sensor
  │
  │ 読み取り結果
  ▼
Sensor Process
  │
  │ SensorData
  ▼
POSIX Message Queue
  │
  │ SensorData
  ▼
Communication Process
  │
  ▼
CloudflareClient
  │
  │ HTTPS POST
  ▼
Cloudflare Worker
  │
  ▼
Cloudflare D1
```

Sensor ProcessとCommunication Processは、Message Queueを介してデータを受け渡す。

一方のプロセスから、もう一方のプロセスの関数や内部データを直接操作しない。

## 3. クラス・データの構成

### 3.1 構成要素と責務

各構成要素の責務を以下に示す。

| 構成要素 | 種類 | 利用プロセス | 責務 |
|---|---|---|---|
| Sensor Process | プロセス | - | センサ取得、SensorData生成、Queue送信を制御する |
| Communication Process | プロセス | - | Queue受信、HTTPS送信、通信結果への対応を制御する |
| Dht11Sensor | クラス | Sensor Process | GPIOを使用してDHT11から温度・湿度を取得する |
| SensorDataMessageQueue | クラス | 両プロセス | POSIX Message QueueによるSensorDataの送受信を行う |
| CloudflareClient | クラス | Communication Process | Cloudflare WorkerとのHTTPS通信を行う |
| SensorData | 構造体 | 両プロセス | センサデータと識別情報を保持する |

### 3.2 Dht11Sensor

Dht11Sensorは、DHT11の読み取りに関する処理を担当する。

担当範囲は以下のとおり。

- GPIOの初期化と解放
- DHT11との通信
- 温度・湿度の読み取り
- 読み取り結果の返却

センサ取得周期、SensorDataの生成、data_idの採番、Message Queueへの送信は担当しない。

### 3.3 SensorDataMessageQueue

SensorDataMessageQueueは、POSIX Message Queueの操作を担当する。

Sensor ProcessではSensorDataの送信に使用する。

Communication ProcessではSensorDataの受信に使用する。

Message Queueの作成・オープン方法、送受信方法、エラー時の動作、リソース管理は`08_05_ipc.md`で定義する。

### 3.4 CloudflareClient

CloudflareClientは、Cloudflare WorkerとのHTTPS通信を担当する。

担当範囲は以下のとおり。

- HTTPS通信の準備
- SensorDataのJSON変換
- HTTP POSTリクエストの送信
- HTTPステータスコードおよび通信結果の取得
- 通信に使用するリソースの管理

Message Queueの操作、センサデータの生成、プロセス全体の制御、通信リトライの判断は担当しない。

通信リトライの判断と実行制御はCommunication Process側の責務とする。

### 3.5 SensorData

SensorDataは、Sensor ProcessとCommunication Processの間で受け渡すデータ構造である。

保持するメンバーは以下のとおり。

| メンバー | 型 | 内容 |
|---|---|---|
| temperature | double | 温度 [℃] |
| humidity | double | 相対湿度 [%RH] |
| timestamp | std::int64_t | センサ取得時刻（UTC Unix秒） |
| data_id | std::uint64_t | センサデータの識別番号 |

Sensor ProcessがSensorDataを生成し、data_idとtimestampを設定する。

Communication ProcessおよびCloudflareClientは、受け取ったdata_idとtimestampを変更しない。

各メンバーの型、値の範囲、採番方法、JSON変換時の制約は`08_03_data_design.md`で定義する。

### 3.6 クラス間の利用関係

各プロセスとクラスの利用関係を以下に示す。

```text
【Sensor Process】

main.cpp
  ├── Dht11Sensor
  └── SensorDataMessageQueue

        SensorData
             │
             ▼
      POSIX Message Queue

【Communication Process】

main.cpp
  ├── SensorDataMessageQueue
  └── CloudflareClient
```

各プロセスのmain.cppは処理全体の制御を担当し、個別機能の詳細は各クラスに分離する。

SensorDataは両プロセスで共通して使用する。

## 4. プロセス間の連携

### 4.1 データの受け渡し

Sensor Processは、生成したSensorDataをMessage Queueへ送信する。

Communication Processは、Message QueueからSensorDataを受信する。

```text
Sensor Process
      │
      │ SensorData送信
      ▼
POSIX Message Queue
      │
      │ SensorData受信
      ▼
Communication Process
```

送信側と受信側で同じSensorDataのデータ構造を使用する。

Message Queueの名前、属性、メッセージサイズ、送受信時の動作は`08_05_ipc.md`で定義する。

### 4.2 Message Queueの利用方針

Message QueueはSensor ProcessとCommunication Processの間のデータ受け渡しに使用する。

各プロセスのQueue利用方針は以下のとおり。

- Sensor ProcessはMessage Queueを作成またはオープンして送信する。
- Communication Processは既存のMessage Queueをオープンして受信する。
- Communication ProcessはMessage Queueを新規作成しない。
- 各プロセスは、自身が使用するQueueのハンドルを管理する。
- Queueの削除とハンドルのクローズは区別する。

具体的なAPIの使用方法と異常時の処理は`08_05_ipc.md`で定義する。

### 4.3 SensorDataの識別情報

data_idとtimestampはSensor Processで設定する。

Communication Processは、受信したSensorDataの識別情報を変更せずにCloudflareClientへ渡す。

HTTP通信を再試行する場合も、同じSensorDataを使用する。

Cloudflare側では`(data_id, timestamp)`の組み合わせを使用してデータの重複を判定する。

## 5. 処理制御の基本方針

### 5.1 main.cppの役割

各プロセスのmain.cppは、プロセス全体の処理を制御する。

主な役割は以下のとおり。

- 必要なクラスの生成
- リソースの初期化
- 各クラスの機能呼び出し
- メイン処理の制御
- エラー発生時の継続・再試行・終了判断
- 終了時のリソース解放

main.cppにセンサ通信、POSIX Message Queueの詳細操作、HTTPS通信の詳細処理を直接記述しない。

個別機能は対応するクラスに分離する。

### 5.2 初期化と終了処理

各プロセスは、処理開始前に必要なクラスとリソースを初期化する。

初期化の依存関係と順序は、各プロセスの詳細設計で定義する。

終了時には、各プロセスが使用しているリソースを解放する。

リソースの所有者、解放方法、解放順序は、それぞれのクラス設計およびプロセス設計で明確にする。

### 5.3 エラー処理の責務

機能クラスは、自身が担当する処理のエラーを検出し、呼び出し元へ結果を返す。

プロセス側は、その結果に基づいて処理を継続するか、再試行するか、終了するかを判断する。

基本的な責務分担は以下のとおり。

| 対象 | エラー検出・報告 | 継続・再試行・終了判断 |
|---|---|---|
| Dht11Sensor | Dht11Sensor | Sensor Process |
| SensorDataMessageQueue | SensorDataMessageQueue | 利用するプロセス |
| CloudflareClient | CloudflareClient | Communication Process |

具体的なエラー条件、戻り値、ログ出力、再試行条件、終了条件は各詳細設計書で定義する。

### 5.4 Sensor Processの制御

Sensor Processは、センサ取得周期を管理する。

Dht11Sensorによる読み取り結果を確認し、正常に取得できた場合にSensorDataを生成する。

生成したSensorDataをMessage Queueへ送信する。

センサ読み取りやQueue送信でエラーが発生した場合の処理は、各エラー条件に応じて制御する。

### 5.5 Communication Processの制御

Communication Processは、Message Queueからの受信とCloudflareへの送信を制御する。

受信したSensorDataをCloudflareClientへ渡し、通信結果を確認する。

通信失敗時の再試行条件や、再試行終了後の処理は`08_08_error_retry.md`で定義する。

### 5.6 設計と実装の対応

プログラム設計書に定義したプロセス、クラス、データ構造、関数仕様と、C++ソースコードの実装内容を対応させる。

実装に必要な仕様が不足している場合は、実装側で独自に判断して補わず、設計を確認・更新する。

## 6. 詳細設計との対応

本書で定義した全体構成をもとに、以下の設計書で各機能を詳細化する。

| 設計書 | 定義する内容 |
|---|---|
| 08_02_file_structure.md | ディレクトリ構成、ソースファイル、ヘッダファイル、設定ファイル、ビルド構成 |
| 08_03_data_design.md | SensorData、data_id、timestamp、JSONデータ、データ型と値の制約 |
| 08_04_sensor.md | Dht11Sensor、Sensor Processのクラス・関数・処理フロー |
| 08_05_ipc.md | SensorDataMessageQueue、POSIX Message Queueの属性・操作・エラー処理 |
| 08_06_communication.md | Communication Processのクラス・関数・受信から送信までの処理 |
| 08_07_cloudflare_client.md | CloudflareClient、libcurl、HTTPSリクエスト、JSON変換、通信結果 |
| 08_08_error_retry.md | エラー分類、エラー処理、HTTP通信リトライ、再試行条件 |
| 08_09_process_flow.md | 各プロセスの処理フロー、初期化・終了、プロセス間連携 |
| 08_10_source_mapping.md | 設計項目とC++ソースコードの対応関係 |

各設計書では、実装に必要な情報を具体的に定義する。

特にクラス設計では、必要に応じて以下を明記する。

- メンバ変数とデータ型
- コンストラクタとデストラクタ
- public関数とprivate関数
- 関数の引数と戻り値
- 関数内の処理順序
- 使用するライブラリおよびOS API
- エラー条件と戻り値
- リソースの所有と解放方法

これらの情報を各機能の責務に応じて配置し、設計書全体で実装に必要な仕様を網羅する。