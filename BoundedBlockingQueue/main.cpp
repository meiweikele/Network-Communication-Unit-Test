#include <iostream>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <thread>
using namespace std;
//定义任务类型(这里用int,实际可能是智能指针或者结构体)
using Task = int;

class BoundBlockingQueue
{
private:
    std::queue<Task> buffer_;  //任务队列：存储任务
    size_t capacity_; //队列容量：最大任务个数
    std::mutex mut_;  //锁：保证同一时间只有一个线程可以访问
    std::condition_variable not_full_; //生产者等待的条件变量（队列不满）
    std::condition_variable not_empty_; //消费者等待的条件变量（队列不空）
    bool is_stop = false;

public:
    BoundBlockingQueue(size_t capacity)   //构造函数
        :capacity_(capacity)
    {

    }
    //生产者:加锁->等空位->唤醒消费者
    void Push(Task task)
    {
        //加锁
        std::unique_lock<std::mutex> lock(mut_);  //使用unique_lock因为条件变量的 wait 函数在阻塞线程时，底层需要释放锁
        //入队
        //wait(lock, 谓词)相当于写了一个while循环，防止虚假唤醒
        //如果当前队列未满，或者is_stop为false时，才会往下执行存入数据，
        //如果当前队列已满，且is_stop为true时，阻塞队列，禁止存入数据
        //方法1：
        not_full_.wait(lock,[this](){
            return buffer_.size() < capacity_ || is_stop;
        });
        //方法2：
        // while(buffer_.size() >= capacity_ && !is_stop)  //如果当前队列已满，且is_stop为true时，阻塞队列，禁止存入数据
        // {
        //     not_full_.wait(lock);
        // }

        // 如果收到停止信号，直接放弃生产
        //为什么不需要判断队列是否为空？
        //因为生产者的任务是生产数据，而不是消费数据。
        //一旦停止，就不允许再生产新任务。至于队列中还有多少任务，应该交给消费者处理。
        if(is_stop) return;
        //存入数据
        buffer_.push(std::move(task));  //数据量过大的情况下采用移动语义减少拷贝
        //唤醒消费者
        not_empty_.notify_one();
    }

    //消费者：出队
    Task pop()
    {
        //加锁
        std::unique_lock<std::mutex> lock(mut_);
        // 如果队列为空，!buffer_.empty()为false，则不执行||后面的is_stop默认为true 消费者在这里阻塞等待
        //如果队列不为空，!buffer_.empty()为true，则||后面的is_stop为false，则执行下一步，取数据
        //如果 is_stop 变成 true，不管队列空不空，都立刻唤醒
        //底层 wait 本质上就是一个 while(!pred()) wait(lock) 的循环。当谓词返回 false 时，线程释放锁并阻塞；返回 true 时，线程重新拿回锁并继续执行
        //方法1：
        not_empty_.wait(lock, [this](){
            return !buffer_.empty() || is_stop;
        });
        //方法2：
        // while(buffer_.empty()&& !is_stop)
        // {
        //     not_empty_.wait(lock);
        // }

        // 停止且队列空了，返回特殊值或抛异常，代表退出
        //为什么需要判断队列是否为空？
        //消费者停止后，必须确保剩余任务已经处理完毕
        // 停止且队列空了，返回特殊值或抛异常，代表退出
        if(is_stop && buffer_.empty()) {
            return -1;
        }
        //读取数据
        Task task = buffer_.front();
        buffer_.pop();
        //唤醒生产者
        not_full_.notify_one();

        return task;
    }

    void stop()
    {
        // 1. 创建 unique_lock，自动加锁
        std::unique_lock<std::mutex> lock(mut_);
        if(!is_stop)
        {
            // 2. 唤醒等待中的生产者
            not_full_.notify_all();
            // 3. 唤醒等待中的消费者
            not_empty_.notify_all();
            // 4. 修改停止标志
            is_stop = true;
        }

        // 5. 函数结束，lock 析构，自动释放锁
    }
};

int main()
{
    system("chcp 65001");
    // 1. 创建一个容量为 5 的阻塞队列（故意设小一点，方便观察队列满时的阻塞现象）
    BoundBlockingQueue queue(5);

    // 2. 启动生产者线程（模拟医疗设备高频发送数据）
    // 模拟 2 个生产者线程，不断往队列里塞数据
    //std::thread 线程对象名( 匿名函数 );
    //1. 外层：std::thread producer1(...)这句话的意思是：我要创建一个新的后台线程，这个线程的名字叫 producer1。括号里 (...) 的内容，就是这个线程一启动，要去执行的代码（任务）。
    //2. 内层：[&queue]() { ... }这是一个 Lambda 表达式（匿名函数）。[&queue]：这是捕获列表。它的意思是：“我这个小函数要用到外面定义的那个 queue，请按引用（&）的方式把它传进来”。（必须用引用，因为如果不用 &，就会拷贝一份队列过去，那生产的数据就存到另一个队列里了，主程序里的队列根本没变）。
    //()：函数参数列表。因为不需要传参，所以是空的。{ ... }：函数体。里面就是具体的生产逻辑。
    //3. 具体的生产逻辑 for 循环
    //循环 20 次，从 1 数到 20。
    //queue.Push(i);：把数字 i 塞进你写的那个阻塞队列里。如果队列满了（容量 5），这里就会阻塞（卡住），直到消费者取走数据腾出空位。
    //std::cout << ...：在屏幕上打印一句话，告诉你“我成功生产了”。
    //std::this_thread::sleep_for(...)：关键的一步。模拟硬件采集数据时的耗时（每次休眠 50 毫秒）。如果不加休眠，这 20 个数据在 0.001 秒内就会全塞进队列，瞬间就把队列塞满，让你看不出多线程交替阻塞的效果。
    std::thread producer1([&queue](){
        for(int i = 0; i < 20; i++) // 每个生产者生产 20 个数据
        {
            queue.Push(i);
            std::cout << "[生产者A]成功生产数据：" << i << std::endl;
            // 模拟生产耗时，让消费者有机会消费
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    });

    std::thread producer2([&queue](){
        for(int i = 0; i <= 120; i++)
        {
            queue.Push(i);
            std::cout << "[生产者B]成功生产数据：" << i << std::endl;
            // 模拟生产耗时，让消费者有机会消费
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    });
    //std::this_thread::sleep_for(std::chrono::seconds(50));
    // 2. 启动消费者线程（模拟后台处理数据）
    // 模拟 2 个消费者线程，不断从队列里取数据
    std::thread consumer1([&queue](){
        while(true)
        {
            Task task;
            task = queue.pop();
            if (task == -1) { // 收到停止信号且队列为空
                std::cout << "[消费者C] 收到停止信号，下班！" << std::endl;
                break;
            }
            std::cout << "[消费者C] 消费数据: " << task << std::endl;
            // 模拟消费耗时
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });

    std::thread consumer2([&queue](){
        while(true)
        {
            Task task;
            task = queue.pop();
            if(task == -1)
            {
                std::cout << "[消费者D] 收到停止信号，下班！" << std::endl;
                break;
            }
            std::cout << "[消费者D] 消费数据: " << task << std::endl;
            // 模拟消费耗时
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });

    // 4. 主线程休眠 1 秒钟，看看上面的线程并发跑得怎么样
    std::this_thread::sleep_for(std::chrono::seconds(20));

    // 6. 等待所有线程安全退出（回收资源）
    producer1.join();
    producer2.join();

    // 5. 触发停止信号
    std::cout << "\n--- 模拟程序关闭，发送停止信号 ---\n" << std::endl;
    //确保生产者数据生成完毕
    queue.stop();

    consumer1.join();
    consumer2.join();

    std::cout << "--- 所有线程已安全退出，程序结束 ---" << std::endl;
    return 0;
}
