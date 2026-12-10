#ifndef SENSOR_DATA_MESSAGE_QUEUE_H
#define SENSOR_DATA_MESSAGE_QUEUE_H

#include "common/SensorData.h"  // Queueで送受信する温湿度データの型を使用する

#include <cstddef>  // std::size_t型など、サイズを表す型を使用する
#include <mqueue.h> // POSIX Message Queueのdescriptor型やAPIを使用する
#include <string>   // Queue名を文字列として保持する

/**
 * @brief SensorData用Linux Message Queueを管理するクラス
 *
 * Sensor ProcessとCommunication Processの
 * Process間通信にPOSIX Message Queueを使用する。
 */
class SensorDataMessageQueue
{
public:
    /**
     * @brief コンストラクタ
     *
     * @param queueName Message Queue名
     * @param createQueue Queueが存在しない場合に作成するか
     */
    SensorDataMessageQueue(
        const std::string& queueName,
        bool createQueue);

    /**
     * @brief デストラクタ
     */
    ~SensorDataMessageQueue();

    /**
     * @brief Message Queueを初期化する
     *
     * @return true 初期化成功
     * @return false 初期化失敗
     */
    bool initialize();

    /**
     * @brief 最後に発生したエラー番号を取得する
     *
     * @return エラー番号。エラーがない場合は0
     */
    int getLastError() const;

    /**
     * @brief SensorDataをQueueへ送信する
     *
     * Queue Fullの場合は待機せず失敗する。
     *
     * @param data 送信するSensorData
     *
     * @return true 送信成功
     * @return false 送信失敗
     */
    bool send(const SensorData& data);

    /**
     * @brief QueueからSensorDataを受信する
     *
     * データが到着するまで待機する。
     *
     * @param data 受信したSensorData
     *
     * @return true 受信成功
     * @return false 受信失敗
     */
    bool receive(SensorData& data);

    /**
     * @brief Message Queueを閉じる
     */
    void close();

    /**
     * @brief Message Queueを削除する
     *
     * Queue自体を明示的に削除する場合に使用する。
     * 通常のProcess終了時には使用しない。
     */
    bool unlinkQueue();

private:
    /**
     * @brief Message Queueを作成またはオープンする
     */
    bool openQueue();

    /**
     * @brief Message Queue名
     */
    std::string m_queueName;

    /**
     * @brief Queueを作成するか
     */
    bool m_createQueue;

    /**
     * @brief Message Queue descriptor
     */
    mqd_t m_queueDescriptor;

    /**
     * @brief Queueがオープン済みか
     */
    bool m_opened;

    /**
     * @brief 最後に発生したエラー番号
     */
    int m_lastError;
};

#endif