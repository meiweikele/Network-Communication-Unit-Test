#include <iostream>
#include <vector>
#include <cstring>
#include <cstdint>
#include <iomanip>
//执行流：
//维护一个内存缓冲区（比如一个字节数组或环形队列）：
//1.每次 read 到数据，先追加到缓冲区的尾部。
//2.检查缓冲区里的数据够不够 16字节。如果不够，直接 return，继续下一次 read。
//3.如果够了，解析包头，拿到里面的 Length。
//4.再判断缓冲区里的数据，够不够 16 + Length 这么长。如果不够，依然 return 等数据。
//5.如果够了，说明一个完整的包凑齐了。我把这包数据切出来，反序列化去处理。
//6.然后把缓冲区指针往后移，准备解析下一个包。这样才能真正保证每次处理的，都是完整且正确的一条消息。”
//拆出完整的包，考虑包是否合法



#define PACKLENGTH 16
const uint32_t MagicNumber = 0xAABBCCDD;
const uint32_t MAX_BODY_LENGTH = 1024 * 1024; // 限制最大包体为 1MB，防止恶意包
class PacketParser
{
private:
    // 这就是我们的“接收缓冲区”，用来存放还没处理完的零碎字节流
    // 使用 vector 因为它底层是连续内存，绝对不会因为遇到 '\0' 就截断
    std::vector<uint8_t> buffer_;
public:
    // 第一步：原材料入池
    // 每次底层 recv 读到数据，不管多少，全塞到缓冲区屁股后面
    void appendData(const uint8_t* data, size_t length)
    {
        buffer_.insert(buffer_.end(), data, data+length);
    }

    //第二步：解析数据
    void processBuffer()
    {
        while(true)
        {
            // --- 检查 1：头够不够？ ---
            // 如果缓冲区里的数据连 16 个字节都没有，说明连头都没收全（半包）
            if(buffer_.size() < PACKLENGTH)
            {
                break;
            }

            uint32_t magic = 0;
            uint32_t body_length = 0;
            uint32_t checksum = 0;
            // 从缓冲区安全拷贝出来（防止内存对齐引发的崩溃）
            std::memcpy(&magic, buffer_.data(), sizeof(uint32_t));
            std::memcpy(&body_length, buffer_.data() + 4, sizeof(uint32_t));
            std::memcpy(&checksum, buffer_.data() + 8, 4); // 第 8 字节是校验和
            // --- 检查 2：魔数对不对？ ---
            if(magic != MagicNumber)
            {
                // 魔数不对，说明数据错位了（可能是上一条数据的残留，或者网络乱码）
                // 我们只删掉最前面的 1 个字节，然后 continue 继续循环
                // 这叫“滑动窗口”，每次挪一点，直到找到真正的暗号
                buffer_.erase(buffer_.begin(), buffer_.begin() + 1);
                continue;
            }

            // 3. 数据长度异常校验（防御性编程）
            // 如果长度超过 1MB，说明绝对是脏数据，不要等它
            //长度异常：说明包头不可靠，甚至可能不是包头，必须保守处理（删 1 字节）。
            if (body_length > MAX_BODY_LENGTH)
            {
                std::cerr << "包体长度异常 (" << body_length << ")，丢弃当前数据重新寻找魔数..." << std::endl;
                buffer_.erase(buffer_.begin(), buffer_.begin() +  PACKLENGTH); // 丢弃包长
                continue;
            }

            // 4. 检查数据是否收全
            size_t total_package_length = PACKLENGTH + body_length;
            if (buffer_.size() < total_package_length)
            {
                break; // 半包，等下次数据
            }

            // 5. 校验和计算（计算包体的字节累加和）
            uint32_t calc_checksum = 0;
            for (size_t i = 0; i < body_length; ++i)
            {
                calc_checksum += buffer_[PACKLENGTH + i];
            }

            // 6. 校验和比对
            if (calc_checksum != checksum)
            {
                std::cerr << "校验和错误！预期: " << checksum << ", 实际: " << calc_checksum << "，丢弃该包" << std::endl;
                // 注意：校验和错误说明数据坏了，但包边界是正确的。
                // 我们要把整个坏包丢弃，而不是只删1个字节（否则会陷入死循环）
                buffer_.erase(buffer_.begin(), buffer_.begin() + total_package_length);
                continue;
            }
            // --- 走到这里，说明终于凑齐了一个完整包！ ---
            // 1. 把包体（跳过前16字节的头）截取出来，放到 complete_body 里
            std::vector<uint8_t> complete_body(buffer_.begin() + PACKLENGTH, buffer_.begin() + total_package_length);

            // 2. 交给业务层去处理（比如转成 XML、画波形、存数据库）
            processBusinessData(complete_body);

            // 3. 最重要的一步：把这个处理完的包，从缓冲区里“抹脖子”删掉
            // 删掉之后，紧接着的下一个包就会顶到最前面，开始下一次循环
            buffer_.erase(buffer_.begin(), buffer_.begin() + total_package_length);
        }
    }
private:
    void processBusinessData(const std::vector<uint8_t>& body)
    {
        std::cout << "成功拼出一个完整包！包体长度: " << body.size() << " 字节" << std::endl;
        std::cout << "成功解析出一个有效包！长度: " << body.size() << " 字节. 内容: ";
        for (auto b : body) {
            std::cout << std::hex << std::setw(2) << std::setfill('0') << (int)b << " ";
        }
        std::cout << std::dec << std::endl;
    }
};

int main()
{
    system("chcp 65001");
    PacketParser parser;
    // 模拟情况 1：半包
    uint8_t half_header[] = {0xDD, 0xCC};
    parser.appendData(half_header, sizeof(half_header));
    // 这个时候调用 processBuffer，它会发现数据不够16字节，直接 break 啥也不干
    parser.processBuffer();

    // 模拟情况 2：网络接着发来了剩下的数据（刚好凑成一个完整包）
    uint32_t length = 5; // 假设包体长度是 5 个字节
    uint8_t packet_data[16 + 5] = {0};
    // 计算包体累加和 (1+2+3+4+5 = 15)
    uint32_t calc_checksum = 15;
    //包体内容
    for (int i = 0; i < 5; ++i) {
        packet_data[16 + i] = i + 1;
    }
    // 填充魔数和长度，校验和
    std::memcpy(packet_data, &MagicNumber, sizeof(uint32_t));
    std::memcpy(packet_data + 4, &length, sizeof(uint32_t));
    std::memcpy(packet_data + 8, &calc_checksum, sizeof(uint32_t)); // 写入校验和

    // 测试 1：正常完整包
    std::cout << "--- 测试 1：正常包 ---" << std::endl;
    parser.appendData(packet_data, sizeof(packet_data));
    parser.processBuffer();

    // 测试 2：校验和错误的包
    std::cout << "--- 测试 2：校验和错误 ---" << std::endl;
    packet_data[16] = 99; // 篡改包体内容，导致校验和对不上
    parser.appendData(packet_data, sizeof(packet_data));
    parser.processBuffer();

    // 测试 3：长度异常（超大）的包
    std::cout << "--- 测试 3：长度异常包 ---" << std::endl;
    uint32_t huge_length = 2000000; // 2MB
    std::memcpy(packet_data + 4, &huge_length, sizeof(uint32_t));
    parser.appendData(packet_data, 16); // 只发头
    parser.processBuffer();

    return 0;
}
