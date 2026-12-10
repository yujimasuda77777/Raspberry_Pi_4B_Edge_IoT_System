
# 08_09 プロセスフロー設計

## 1. 目的・対象範囲

本書では、Sensor ProcessとCommunication Processの起動から終了までの処理フローを定義する。

対象はRaspberry Pi上のEdge Applicationとし、Cloudflare WorkerおよびD1内部の処理は対象外とする。

本書では、08_01～08_08で定義したクラス、データ、Message Queue、通信、エラー処理の設計を、実際の処理順序に沿って整理する。

## 2. プロセス全体の動作

本システムは、Sensor ProcessとCommunication Processの2つのプロセスで構成する。

```text
DHT11
  |
  v
Sensor Process
  |
  | SensorData
  v
POSIX Message Queue
  |
  v
Communication Process
  |
  | HTTPS POST
  v
Cloudflare Worker
  |
  v
Cloudflare D1
```

### 2.1 各プロセスの役割

| プロセス | 主な処理 |
|---|---|
| Sensor Process | DHT11読み取り、SensorData生成、Queue送信 |
| Communication Process | Queue受信、JSON生成、HTTPS送信、通信リトライ |

両プロセスはMessage Queueを介して連携する。

Sensor Processは通信処理の完了を待たず、Queueへの送信後に次のセンサー処理へ進む。

Communication ProcessはQueueからデータを受信し、1件ずつHTTPS送信する。

### 2.2 systemdによる起動順序

systemdによる通常起動時は、以下の順序とする。

```text
Raspberry Pi OS起動
  |
  v
systemd
  |
  v
Communication Process起動
  |
  v
Sensor Process起動
  |
  v
両プロセスの初期化完了
  |
  v
通常処理
```

systemd Unitでは、Sensor Process側に以下の設定を行う。

- Wants=communication-process.service
- After=communication-process.service

これにより、Sensor Processの起動時にはCommunication Processの起動が要求され、Communication Processの起動処理後にSensor Processが起動する。

ただし、Communication Processが起動に失敗した場合でもSensor Processの起動を妨げない。

Communication ProcessはQueueが存在しない場合に1秒間隔で接続を再試行するため、Queueの作成タイミングに依存せず動作できる。

## 3. Sensor Processの起動・定常処理・終了

### 3.1 起動処理

Sensor Processの起動時は、以下の順序で処理する。

```text
Sensor Process起動
  |
  v
SIGINT・SIGTERM登録
  |
  v
Dht11Sensor生成
  |
  v
DHT11初期化
  |
  v
Message Queue初期化
  |
  v
data_id初期化
  |
  v
定常処理開始
```

DHT11またはMessage Queueの初期化に失敗した場合は、エラーをログに出力してプロセスを終了する。

Message QueueはSensor Processが作成またはオープンする。

### 3.2 定常処理

Sensor Processは、以下の処理を繰り返す。

```text
DHT11読み取り
  |
  v
読み取り成功？
  |
  +-- YES --> SensorData生成
  |              |
  |              v
  |          Queue送信
  |
  +-- NO ---> エラーログ出力
                 |
                 v
             次周期へ

  |
  v
5秒待機
  |
  v
次の読み取り
```

センサー読み取りに成功した場合のみSensorDataを生成する。

Queue送信に失敗してもSensor Processは停止せず、次の周期へ進む。

### 3.3 センサー読み取り

DHT11の読み取りは最大3回まで試行する。

| 項目 | 処理 |
|---|---|
| 初回読み取り | DHT11から温度・湿度を取得 |
| 読み取り失敗 | エラーをログ出力 |
| 再試行待機 | 500ms |
| 最大試行回数 | 3回 |

3回すべて失敗した場合は、その周期のSensorDataを生成しない。

### 3.4 取得周期

センサー読み取りおよびQueue送信の処理後、5秒間待機する。

待機は1秒単位で行い、各待機の前に終了要求を確認する。

したがって、実際の読み取り開始間隔は、処理時間を含めて5秒より長くなる場合がある。

### 3.5 終了処理

SIGINTまたはSIGTERMを受信した場合、終了要求フラグを設定する。

定常処理の終了後、Message Queueをクローズしてプロセスを終了する。

Dht11SensorのデストラクタでGPIOを解放する。

Message Queue自体は削除しない。

## 4. SensorData生成とQueue送信

### 4.1 SensorData生成

DHT11の読み取りに成功した場合、以下の項目を設定する。

| 項目 | 設定内容 |
|---|---|
| temperature | DHT11から取得した温度 |
| humidity | DHT11から取得した湿度 |
| timestamp | データ取得時のUTC Unix秒 |
| data_id | Sensor Processが管理する識別番号 |

data_idはSensor Process内で1から開始し、SensorDataを生成するたびに加算する。

センサー読み取りに失敗した場合はSensorDataを生成しないため、data_idも消費しない。

Queue送信に失敗した場合でも、生成済みdata_idを戻さない。

### 4.2 Queue送信

SensorDataの生成後、Message Queueへ送信する。

| 項目 | 仕様 |
|---|---|
| Queue名 | `/raspberry_pi_edge_iot_sensor_data` |
| 最大メッセージ数 | 100 |
| 送信方式 | 非ブロッキング |
| メッセージサイズ | `sizeof(SensorData)` |

Queue送信に成功した場合は、次の取得周期へ進む。

Queue Fullなどで送信に失敗した場合は、エラーをログに出力して当該データを破棄する。送信の空きを待つ処理や、後から再送する処理は行わない。

## 5. Communication Processの起動・受信処理

### 5.1 起動処理

Communication Processの起動時は、以下の順序で処理する。

```text
Communication Process起動
  |
  v
SIGINT・SIGTERM登録
  |
  v
環境変数取得
  |
  v
Message Queue初期化
  |
  v
CloudflareClient生成・初期化
  |
  v
定常処理開始
```

取得する環境変数は以下とする。

- `CLOUDFLARE_WORKER_URL`
- `CLOUDFLARE_SHARED_SECRET`

環境変数が未設定または空の場合は、エラーをログに出力して終了する。

### 5.2 Message Queue初期化

Communication Processは、Sensor Processが作成した既存のMessage Queueをオープンする。

Communication ProcessからQueueを新規作成してはならない。

Queueが存在しない場合は、1秒間隔で初期化を再試行する。

その他の初期化エラーはエラーをログに出力してプロセスを終了する。

### 5.3 受信処理

初期化完了後、Message QueueからSensorDataを受信する。

```text
Queue受信待ち
  |
  v
SensorData受信
  |
  v
終了要求確認
  |
  v
HTTPS送信処理
  |
  v
次の受信待ち
```

Queueにデータがない場合は、受信処理で待機する。

受信に成功した場合は、受信したSensorDataを変更せずに送信処理へ渡す。

### 5.4 受信エラー

受信エラーは以下のように扱う。

| エラー | 処理 |
|---|---|
| EINTR | 終了要求を確認し、終了要求がなければ受信処理へ戻る |
| その他の受信エラー | エラーログを出力し、1秒待機して再試行 |
| データサイズ不一致 | 不正データとして破棄 |

## 6. HTTPS送信・リトライ処理

### 6.1 HTTPS送信

受信したSensorDataをCloudflareClientへ渡し、Cloudflare WorkerへHTTPS POSTする。

```text
SensorData
  |
  v
JSON生成
  |
  v
HTTP Header設定
  |
  v
HTTPS POST
  |
  v
HTTPレスポンス取得
  |
  v
送信結果判定
```

JSONには以下の項目を設定する。

- `data_id`
- `temperature`
- `humidity`
- `timestamp`

認証にはHTTP Header `X-Edge-IoT-Shared-Secret`を使用する。

### 6.2 通信結果の判定

| 結果 | 判定 |
|---|---|
| HTTP 2xx | 成功 |
| HTTP 3xx・4xx | 失敗、リトライしない |
| HTTP 5xx | 失敗、リトライする |
| libcurl通信エラー | 失敗、リトライする |

HTTP通信のタイムアウトは、通信全体および接続確立までをそれぞれ5秒とする。

### 6.3 リトライ処理

リトライ対象のエラーが発生した場合、初回送信を含めて最大4回送信する。

| 試行 | 待機時間 |
|---|---:|
| 初回送信 | なし |
| 1回目の再送 | 1秒 |
| 2回目の再送 | 2秒 |
| 3回目の再送 | 4秒 |

HTTP 4xxなどリトライ対象外のエラーでは、再送しない。

### 6.4 リトライ時のデータ

リトライ時は、最初に受信したSensorDataをそのまま使用する。

`data_id`、`temperature`、`humidity`、`timestamp`を変更してはならない。

途中で送信に成功した場合は、そのデータの処理を終了して次のQueue受信へ進む。

最大回数まで送信に失敗した場合は、エラーログを出力して当該データの処理を終了する。

## 7. 異常系・データ破棄・プロセス停止

### 7.1 データが破棄される条件

以下の場合、対象のSensorDataは再取得・再送されない。

| 発生箇所 | 条件 | データの扱い |
|---|---|---|
| Sensor Process | センサー読み取りが3回失敗 | SensorDataを生成しない |
| Sensor Process | Queue送信失敗 | 生成済みデータを破棄 |
| Communication Process | HTTP 3xx・4xx | リトライせず処理終了 |
| Communication Process | 最大リトライ回数まで送信失敗 | データを破棄 |
| Communication Process | 受信データサイズ不一致 | 不正データを破棄 |

本システムでは、未送信データをファイルなどへ永続化する機能は設けない。

### 7.2 Message Queueの保持

`mq_close()`はプロセスが使用しているQueue descriptorを閉じる処理であり、Message Queue自体を削除する処理ではない。

通常のプロセス終了時には`mq_unlink()`を実行しない。

そのため、Queue内に未受信のメッセージが残っている場合、プロセス再起動後もQueueが残っていれば、そのメッセージを受信できる。

ただし、OS再起動などでMessage Queueが失われた場合、未送信データは復旧できない。

### 7.3 プロセス停止順序

正常停止時は以下の順序とする。

```text
Sensor Process停止
  |
  v
新規SensorData生成停止
  |
  v
Communication Process停止
```

systemdのUnit間の順序設定により、Sensor Processを先に停止し、その後Communication Processを停止する。

Sensor ProcessのUnitにはCommunication Processに対する`After=`を設定する。

systemdでは起動順序と停止順序が逆になるため、Communication Processが先に起動し、Sensor Processが先に停止する。

Communication Process停止時にQueue内の未受信データをすべて送信し終える保証は設けない。未処理データはQueueが残っている間は保持されるが、永続保存は保証しない。

### 7.4 systemdによる再起動

プロセスが異常終了した場合は、systemdのサービス設定に従って再起動する。

プログラム内リトライはセンサー読み取りや通信などの個別処理を対象とし、systemdによる再起動はプロセス自体の異常終了を対象とする。

## 8. 上位設計・後続設計との対応

本書は以下の設計内容を処理順序として整理したものである。

| 設計書 | 本書との対応 |
|---|---|
| 08_01_system_overview.md | プロセス構成・役割 |
| 08_02_file_structure.md | 対象ファイル・クラス構成 |
| 08_03_data_design.md | SensorData・データ識別 |
| 08_04_sensor.md | センサー読み取り・Sensor Process |
| 08_05_ipc.md | Message Queue送受信 |
| 08_06_communication.md | HTTPS通信・Communication Process |
| 08_07_cloudflare_client.md | CloudflareClient |
| 08_08_error_retry.md | エラー処理・リトライ |

次の`08_10_source_mapping.md`では、各設計内容と実装対象のソースファイルを対応付ける。
