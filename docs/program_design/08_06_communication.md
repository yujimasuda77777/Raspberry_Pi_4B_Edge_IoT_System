# 08_06 通信処理設計

## 1. 目的・対象範囲

本書では、Communication Processの処理設計を定義する。

Communication Processは、Message QueueからSensorDataを受信し、Cloudflare WorkerへHTTPS POSTで送信する。

対象範囲は以下とする。

- 起動時の設定取得と初期化
- Message QueueからのSensorData受信
- CloudflareClientによるHTTP送信
- HTTP通信結果の判定
- 通信失敗時のリトライ
- プロセス終了処理

CloudflareClient内部のHTTP通信処理の詳細は、別途クラス詳細設計で定義する。

## 2. Communication Processの役割と責務

### 2.1 Communication Processの役割

Communication Processは、Sensor Processから受け取ったSensorDataをCloudflare Workerへ送信する。

基本的な処理の流れは以下のとおり。

```text
Sensor Process
      |
      v
Message Queue
      |
      v
Communication Process
      |
      v
CloudflareClient
      |
      v
HTTPS POST
      |
      v
Cloudflare Worker
```

### 2.2 Communication Processの責務

Communication Processは以下を担当する。

- 環境変数から通信設定を取得する
- Message Queueをオープンする
- CloudflareClientを初期化する
- Message QueueからSensorDataを受信する
- CloudflareClientを呼び出してデータを送信する
- 通信結果に応じてリトライを制御する
- 終了要求を受け付けて終了処理を行う

### 2.3 Communication Processが担当しない処理

以下は担当しない。

- DHT11からのデータ取得
- GPIO制御
- SensorDataの生成
- `data_id`の新規生成
- `timestamp`の新規生成
- D1への直接アクセス
- ブラウザへのデータ表示

SensorDataの生成はSensor Process、データ保存はCloudflare Worker側が担当する。

## 3. 対象ファイルとクラス構成

### 3.1 対象ファイル

| ファイル | 役割 |
|---|---|
| `src/communication/main.cpp` | Communication Processのメイン処理 |
| `include/communication/CloudflareClient.h` | CloudflareClientのクラス宣言 |
| `src/communication/CloudflareClient.cpp` | CloudflareClientの実装 |
| `include/ipc/SensorDataMessageQueue.h` | Message Queue操作クラスの宣言 |
| `src/ipc/SensorDataMessageQueue.cpp` | Message Queue操作クラスの実装 |
| `include/common/SensorData.h` | SensorDataのデータ構造 |

### 3.2 クラスの責務分担

| クラス・ファイル | 担当する処理 |
|---|---|
| `main.cpp` | 起動・終了、受信、送信呼び出し、リトライ制御 |
| `SensorDataMessageQueue` | Message Queueのオープン、受信、クローズ |
| `CloudflareClient` | JSON生成、HTTP通信、HTTPステータス取得、通信エラー判定 |

`main.cpp`はHTTP通信ライブラリの詳細を直接扱わない。

HTTP通信に必要な処理はCloudflareClientに集約する。

## 4. 起動時の初期化処理

### 4.1 シグナルハンドラーの登録

起動時にSIGINTとSIGTERMのシグナルハンドラーを登録する。

シグナルを受信した場合は、終了要求フラグを設定する。

シグナルハンドラー内では、通信処理やリソース解放などの終了処理を実行しない。

### 4.2 環境変数の取得

以下の環境変数から通信設定を取得する。

| 環境変数 | 用途 |
|---|---|
| `CLOUDFLARE_WORKER_URL` | Cloudflare Workerの送信先URL |
| `CLOUDFLARE_SHARED_SECRET` | Worker認証用の共有シークレット |

実際の設定ファイルは以下とする。

```text
/etc/raspberry-pi-edge-iot/communication.env
```

環境変数が未設定、または空文字列の場合は初期化失敗としてプロセスを終了する。

共有シークレットをログへ出力してはならない。

### 4.3 Message Queueの初期化

SensorDataMessageQueueを生成し、既存のMessage Queueをオープンする。

Queueが存在しない場合、Communication ProcessはQueueを作成しない。

オープン失敗時の再試行については、08_05の設計方針に従う。

### 4.4 CloudflareClientの初期化

取得したWorker URLとShared SecretをCloudflareClientのコンストラクタへ渡す。

続いて `initialize()` を呼び出す。

初期化に失敗した場合はエラーを記録し、Message Queueをクローズしてプロセスを終了する。

### 4.5 初期化の処理順序

```text
Communication Process起動
        |
        v
シグナルハンドラー登録
        |
        v
環境変数取得
        |
        v
Message Queue初期化
        |
        v
CloudflareClient生成
        |
        v
CloudflareClient初期化
        |
        v
メインループ開始
```

## 5. SensorDataの受信とHTTP送信

### 5.1 メインループ

初期化成功後、終了要求が設定されるまで以下の処理を繰り返す。

1. Message QueueからSensorDataを受信する。
2. 受信に失敗した場合は終了要求の有無を確認する。
3. 終了要求がなければエラーを記録し、次の受信処理へ進む。
4. 受信成功後、終了要求の有無を確認する。
5. 終了要求がなければCloudflareClientで送信する。
6. 送信結果に応じてリトライを制御する。
7. 次のSensorDataの受信へ進む。

### 5.2 SensorDataの扱い

受信するSensorDataは以下の4項目を持つ。

| 項目 | 型 | 用途 |
|---|---|---|
| `data_id` | `std::uint64_t` | データ識別子 |
| `temperature` | `double` | 温度 |
| `humidity` | `double` | 湿度 |
| `timestamp` | `std::int64_t` | センサー取得時刻 |

Communication ProcessはSensorDataの値を変更しない。

`data_id`と`timestamp`も新たに生成しない。

### 5.3 HTTP送信

CloudflareClientの以下の関数を呼び出す。

```cpp
bool sendSensorData(const SensorData& data);
```

送信先URLは環境変数 `CLOUDFLARE_WORKER_URL` から取得した値とする。

HTTPメソッドはPOSTを使用する。

HTTP通信とJSON生成はCloudflareClientが担当する。

### 5.4 JSONデータ

送信するJSONは以下の形式とする。

```json
{
  "data_id": 1,
  "temperature": 25.4,
  "humidity": 60.0,
  "timestamp": 1750000000
}
```

SensorDataとJSONの対応は以下のとおり。

| SensorData | JSON |
|---|---|
| `data_id` | `data_id` |
| `temperature` | `temperature` |
| `humidity` | `humidity` |
| `timestamp` | `timestamp` |

温度と湿度は小数点以下1桁で出力する。

JSONの数値は08_03で定義した安全な数値範囲を満たすこと。

### 5.5 HTTPヘッダー

以下のHTTPヘッダーを使用する。

| ヘッダー | 値 |
|---|---|
| `Content-Type` | `application/json` |
| `X-Edge-IoT-Shared-Secret` | 環境変数から取得した共有シークレット |

共有シークレットはHTTPヘッダーに設定し、ログには出力しない。

## 6. HTTP通信結果の判定

### 6.1 判定方法

CloudflareClientの `sendSensorData()` の戻り値で送信成功・失敗を判定する。

失敗した場合は、`isRetryableError()` によって再送対象かどうかを確認する。

HTTPステータスコードは `getLastHttpStatusCode()` で取得できる。

### 6.2 HTTPステータスによる判定

| HTTPステータス | 判定 | 動作 |
|---|---|---|
| 2xx | 成功 | 次のSensorDataを受信 |
| 4xx | 失敗 | リトライしない |
| 5xx | 失敗 | リトライする |
| その他 | 失敗 | リトライしない |

HTTP 2xxの場合は送信成功とする。

HTTP 5xxの場合は一時的なサーバー側エラーの可能性があるため、リトライ対象とする。

HTTP 4xxおよびその他のHTTPステータスはリトライ対象外とする。

### 6.3 通信エラー

libcurlによる通信処理が失敗した場合は、リトライ対象とする。

対象となる例は以下のとおり。

- DNS解決失敗
- TCP接続失敗
- TLS接続失敗
- 接続タイムアウト
- 通信タイムアウト
- その他のlibcurl通信エラー

### 6.4 タイムアウト

HTTP通信には以下のタイムアウトを設定する。

| 設定 | 値 |
|---|---:|
| 通信全体のタイムアウト | 5秒 |
| 接続確立のタイムアウト | 5秒 |

libcurlの通信全体のタイムアウトは5秒とする。

接続確立のタイムアウトも5秒とし、接続処理が長時間継続しないようにする。

## 7. リトライ・終了処理

### 7.1 リトライ回数

初回送信を含め、最大4回送信する。

内訳は以下のとおり。

- 初回送信：1回
- リトライ：最大3回

### 7.2 リトライ待機時間

リトライ前の待機時間は以下とする。

| 送信結果 | 次の送信までの待機時間 |
|---|---:|
| 初回送信失敗 | 1秒 |
| 1回目のリトライ失敗 | 2秒 |
| 2回目のリトライ失敗 | 4秒 |
| 3回目のリトライ失敗 | 再送しない |

待機時間は1秒、2秒、4秒の順に設定する。

### 7.3 リトライ処理

リトライ対象のエラーが発生した場合は、最大回数に達するまで同じSensorDataを再送する。

処理の流れは以下のとおり。

```text
初回送信
   |
   +---- 成功 ----> 次のデータ
   |
   +---- 失敗
           |
           v
      再送対象か確認
           |
      +---- 対象外 ----> 次のデータ
      |
      +---- 対象
              |
              v
         待機して再送
              |
              v
         最大4回まで繰り返す
              |
              v
         すべて失敗
              |
              v
         エラー記録・データ破棄
```

### 7.4 リトライ時のデータ

リトライ時には同じSensorDataを使用する。

以下の値を変更してはならない。

- `data_id`
- `temperature`
- `humidity`
- `timestamp`

リトライのためにSensorDataを新しく生成しない。

### 7.5 リトライ失敗時の動作

最大リトライ回数まで送信しても成功しない場合は、エラーをログへ出力する。

そのSensorDataの処理を終了し、次のSensorDataの受信へ進む。

送信に失敗したSensorDataをローカルファイルなどへ保存する機能は設けない。

したがって、すべてのリトライに失敗したデータは破棄される。

### 7.6 終了要求の確認

SIGINTまたはSIGTERMを受信した場合は終了要求フラグを設定する。

メインループでは終了要求を確認し、終了処理へ移行する。

リトライ待機中も1秒ごとに終了要求を確認する。

終了要求が設定された場合は、残りのリトライを実行しない。

HTTP通信の実行中に終了要求が発生した場合は、通信処理の終了後に終了要求を確認する。HTTP通信には最大5秒のタイムアウトを設定する。

### 7.7 Queue受信中の終了

Message Queueの受信処理はブロッキング処理である。

SIGINTまたはSIGTERMによって受信処理が中断された場合は、終了要求の有無を確認する。

終了要求が設定されている場合は、メインループを終了する。

### 7.8 終了処理

終了時には以下を行う。

1. メインループを終了する。
2. Message Queueをクローズする。
3. 終了ログを出力する。
4. プロセスを終了する。

Message Queueのクローズには `mq_close()` を使用する。

通常の終了処理では `mq_unlink()` を実行しない。

Queue自体は削除せず、POSIX Message Queueの存続ルールに従う。

CloudflareClientのlibcurl関連リソースの解放方法は、CloudflareClientのクラス詳細設計で定義する。

## 8. 上位設計・後続設計との対応

| 設計書 | 関連内容 |
|---|---|
| 08_01 | プログラム全体の構成とプロセス間連携 |
| 08_02 | ファイル構成とクラス配置 |
| 08_03 | SensorDataのデータ構造とJSON形式 |
| 08_05 | Message Queueの受信処理 |
| 08_07 | CloudflareClientのクラス詳細設計 |
| 08_08 | エラー処理とリトライ |
| 08_09 | ログ出力 |
| 08_10 | 動作確認・検証 |

本書ではCommunication Process全体の処理順序と責務を定義する。

CloudflareClient内部のメンバー変数、関数、libcurlの設定・解放処理は、08_07で定義する。