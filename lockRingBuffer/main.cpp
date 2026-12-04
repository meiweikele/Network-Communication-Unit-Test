#include <iostream>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <chrono>
using namespace std;
//环形队列加锁的消费者与生产者模型
using Task = int;

class lockRingBuffer
{
private:
    vector<Task> buffer_;  //环形队列
    size_t capacity_;    //队列容量
    std::condition_variable not_full_;        //条件变量的生产者(未满)
    std::condition_variable not_empty_;        //条件变量的消费者(未空)
    size_t head_ = 0;        //读指针
    size_t tail_ = 0;        //写指针
    std::mutex mtx_;     //互斥锁
    bool is_stop = false;  //停止标志位

public:
    explicit lockRingBuffer(size_t capacity)
        :capacity_(capacity + 1)   //区分空与满
    {
        buffer_.resize(capacity_);
    }

    //生产者
    void Push(Task task)
    {
        std::unique_lock<std::mutex> lock(mtx_);
        //队列不满，则存入数据
        //队列满了，则阻塞
        not_full_.wait(lock, [this](){
            return (tail_ + 1) % capacity_ != head_ || is_stop;
        });
        //如果标志位为真，则停止生产，并返回
        if(is_stop)  return;
        //存入数据
        buffer_[tail_] = task;
        //更新写指针
        tail_ = (tail_ + 1) % capacity_ ;
        //唤醒线程
        not_empty_.notify_one();
    }
    //消费者
    Task Pop()
    {
        std::unique_lock<std::mutex> lock(mtx_);
        //队列空了，则阻塞
        //队列不空，则读数据
        not_empty_.wait(lock, [this](){
            return tail_ != head_ || is_stop;
        });
        if(tail_ == head_ && is_stop)  return -1;
        //取数据
        Task task = std::move(buffer_[head_]);
        //更新读指针
        head_ = (head_ + 1) % capacity_;
        //唤醒线程
        not_full_.notify_one();

        return task;
    }

    void Stop()
    {
        std::unique_lock<std::mutex> lock(mtx_);
        if(!is_stop)
        {
            is_stop = true;
            not_empty_.notify_all();
            not_full_.notify_all();
        }
    }
};
int main()
{
    system("chcp 65001");
    lockRingBuffer buffer(5);
    //生产者
    std::thread producer([&buffer](){
        for(int i = 0; i < 20; i++)
        {
            buffer.Push(i);
            std::cout << "生产者成功生产:" << i << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        std::cout << "生产者生产完成" << std::endl;
    });

    std::thread cosumer([&buffer](){
        Task task;
        while(true)
        {
            task = buffer.Pop();
            if(task == -1)
            {
                std::cout << "消费者停止消费" << std::endl;
                break;
            }
            std::cout << "消费者成功消费:" << task << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        std::cout << "生产者消费完成" << std::endl;
    });
    std::this_thread::sleep_for(std::chrono::seconds(2));
    producer.join();
    std::cout << "输出停止标志位" << std::endl;
    buffer.Stop();
    cosumer.join();
    std::cout << "线程关闭" << std::endl;
    return 0;
}
