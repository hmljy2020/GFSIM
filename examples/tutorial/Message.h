#pragma once

namespace tutorial {
// class/struct payload：SimQueue<Message> 实际保存 shared_ptr<Message>。
// 故意使用 const 字段：共享对象不等于可以并发修改对象。
struct Message {
    const unsigned id;
    const int value;
    Message(unsigned idValue, int data) : id(idValue), value(data) {}
};
}
