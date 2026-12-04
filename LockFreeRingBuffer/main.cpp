#include <iostream>
#include <vector>
#include <atomic>
#include <thread>
// =========================================================
// 单生产者-单消费者（SPSC）无锁环形队列 (Lock-Free Ring Buffer)：存储拆分好的数据包
//1.为什么没有 wait？” 该怎么答满分？
//这段代码确实没有使用 wait，因为这是一个基于无锁（Lock-Free）和事件驱动的专属环形队列。主要原因有两点：
//第一，底层网络线程绝不能 wait。比如网络线程调用 write 时，如果队列满了，我绝对不能用 wait 把网络线程阻塞住，
//因为这会拖垮整个网卡的收包效率。我的处理是直接返回 0（记录告警）或覆盖最老数据，保证网络线程永远畅通。
//第二，消费者不需要 wait。这段架构里，每个设备拥有独立的队列。网络线程 write 完数据后，如果发现不够一个完整包，
//它直接 break 去跑下一次 epoll_wait。如果攒够了一个完整包，它会主动调用 dispatch 把任务分发给后台线程池。
//后台线程池通过任务队列的 condition_variable 来 wait 等待任务，而不是在环形队列上空转。
//总结： 环形队列在这里主要解决的是‘字节流的拼包与半包缓冲’，而不是用来做线程间的通信媒介；
//真正的线程间通信，是由后面的 ThreadPool::dispatch 完成的。”
//2.如果真要在这个环形队列里加 wait，怎么加？
//“如果业务的并发量真的极大，且我们必须严格控制队列不能丢数据，我会把环形队列改成互斥锁 + 条件变量的版本。
//在 write 发现满的时候调用 not_full_.wait，在消费者 consume 之后调用 not_full_.notify_all。但这会牺牲掉原子操作带来的微秒级性能。在我的医疗场景里，有界覆盖或丢弃是更合理的业务容错。”
// =========================================================
template <typename T>
class LockFreeRingBuffer
{
private:
    std::vector<T> buffer_;  //任务队列
    size_t capacity_; //最大容量
    // 核心：使用 atomic 修饰读和写指针
    // 因为只有一个生产者和一个消费者，它们各自只修改自己的指针，不会发生写冲突
    std::atomic<size_t> read_; // 消费者读指针
    std::atomic<size_t> write_; // 生产者写指针
public:
    //explicit:禁止编译器进行隐式类型转换
    explicit LockFreeRingBuffer(size_t capacity):capacity_(capacity + 1),read_(0), write_(0){  //构造函数
        buffer_.resize(capacity_);  //一次性把连续内存分配好，后续无论怎么环回读写，都不会再触发内存重分配,分配具体的物理内存大小
    };

    // 生产者：入队（绝对不需要加锁！）
    bool push(const T& item)
    {
        // 1. relaxed: 读自己的写指针，不需要任何同步，自己写自己读，直接拿最快
        size_t current_write = write_.load(std::memory_order_relaxed);
        size_t next_write = (current_write + 1) % capacity_;  //通过取模（求余数）运算,获取下一个值，“环”的灵魂
        // 2. acquire: 读消费者的读指针。确保能看到消费者最新释放的空位
        size_t current_read = read_.load(std::memory_order_acquire);
        // 3. 判断是否满了
        if(next_write == current_read)
        {
            return false; // 队列满，丢弃或返回错误
        }
        // 4. 写入数据到连续内存中
        buffer_[current_write] = item;
        //核心：release 语义更新写指针。
        // 保证：必须等第4步的数据写入内存后，才更新 tail_，防止消费者看到指针变了但数据还没写好（指令重排）
        write_.store(next_write, std::memory_order_release);
        return true;
    }
    // 消费者：出队（绝对不需要加锁！）
    bool pop(T& out_item)
    {
        // 1. relaxed: 读自己的读指针，极速加载
        size_t current_read = read_.load(std::memory_order_relaxed);
        // 2. acquire: 读生产者的写指针，确保能看到生产者最新写入的数据
        size_t current_write = write_.load(std::memory_order_acquire);
        // 3. 判断是否空了
        if(current_read == current_write)
        {
            return false;
        }
        // 4. 取出数据（使用 std::move 移动语义，避免深拷贝）
        out_item = std::move(buffer_[current_read]);
        // 5. 核心：release 语义更新读指针。
        // 保证：必须等第4步数据彻底取走后，才更新 read_，这样生产者才能安全地覆盖这块内存。
        read_.store((current_read + 1) % capacity_, std::memory_order_release);
        return true;
    }
};

int main()
{
    system("chcp 65001");
    // 容量为 10 的无锁队列（底层实际容量为 11）
    LockFreeRingBuffer<int> queue(10);
    //生产者线程
    std::thread producer([&queue](){
        for(int i = 0; i <= 20; i++)
        {
            while (!queue.push(i)) {
                // 如果队列满了，让出 CPU 时间片，避免死循环占满核心
                std::this_thread::yield();
            }
            std::cout << "[生产者] 写入: " << i << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));

        }
    });
    //消费者线程
    std::thread consumer([&queue](){
        int val;
        for(int i = 0; i <= 20; i++)
        {
            while (!queue.pop(val)) {
                std::this_thread::yield(); // 队列为空，让出 CPU
            }
            std::cout << "[消费者] 读出: " << val << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(50)); // 消费慢于生产
        }
    });

    // 等待两个线程执行完毕
    producer.join();
    consumer.join();

    std::cout << "程序安全退出" << std::endl;

};
