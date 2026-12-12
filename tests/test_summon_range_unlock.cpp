#include "summon_range_unlock_pure.h"
#include <cassert>
#include <cstdio>
#include <cstring>

// 宿主测试：只验证纯逻辑（坐标解码 / 改写 / 距离 / 新鲜度 / 状态名）。
// 编译：g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -I. \
//       tests/test_summon_range_unlock.cpp -o /tmp/sru_test && /tmp/sru_test

static uint8_t frame[8];

static void fill(int32_t latMicro, int32_t lonMicro, uint8_t byte7) {
  sruEncodeCoordsPure(frame, latMicro, lonMicro, byte7);
}

int main() {
  unsigned checks = 0;

  // 编码 / 解码往返，含负数与经度符号位（bit 56）。
  fill(31123456, 121987654, 0xA6u);
  SruCoordsPure c = sruDecodeCoordsPure(frame);
  assert(c.latMicro == 31123456); assert(c.lonMicro == 121987654); ++checks;
  fill(-31123456, -121987654, 0x00u);
  c = sruDecodeCoordsPure(frame);
  assert(c.latMicro == -31123456); assert(c.lonMicro == -121987654); ++checks;
  fill(-90000000, 180000000, 0x7Fu);
  c = sruDecodeCoordsPure(frame);
  assert(c.latMicro == -90000000); assert(c.lonMicro == 180000000); ++checks;
  // 经度最高位（整体 bit 56）落在 byte 7 的 bit 0：lat=0、lon=-1 时
  // bits 28..56 全为 1，byte 0..2 为 0、byte 3 为 0xF0、byte 4..6 为 0xFF。
  fill(0, -1, 0x00u);
  assert((frame[7] & 0x01u) == 0x01u); ++checks;
  assert(frame[0] == 0x00u && frame[1] == 0x00u && frame[2] == 0x00u &&
         frame[3] == 0xF0u && frame[4] == 0xFFu && frame[5] == 0xFFu &&
         frame[6] == 0xFFu); ++checks;
  // byte7 参数只影响 bit 1..7，绝不能盖掉经度符号位。
  fill(0, -1, 0xFEu);
  assert(frame[7] == 0xFFu); ++checks;

  // 可信度：全 0 与越界都不接受。
  assert(!sruCoordsPlausiblePure(0, 0)); ++checks;
  assert(!sruCoordsPlausiblePure(90000001, 0)); ++checks;
  assert(!sruCoordsPlausiblePure(0, -180000001)); ++checks;
  assert(sruCoordsPlausiblePure(31123456, 121987654)); ++checks;
  fill(0, 0, 0x00u);
  assert(!sruCarFrameAcceptablePure(frame)); ++checks;
  fill(31123456, 121987654, 0x00u);
  assert(sruCarFrameAcceptablePure(frame)); ++checks;

  // 改写：lat/lon 全部取车辆坐标，byte 7 的 bit 1..7 保留原厂值、bit 0 跟车辆走。
  uint8_t stock[8], car[8], out[8];
  // 车辆经度为正（bit 56 = 0）、原厂 byte7 的 bit1..7 全 1。
  sruEncodeCoordsPure(stock, 31200000, 122000000, 0xFEu);
  sruEncodeCoordsPure(car, 31123456, 121987654, 0x00u);
  assert(stock[7] == 0xFEu && car[7] == 0x00u); ++checks;
  sruBuildPatched3dbPure(out, stock, car);
  for (uint8_t i = 0; i < 7; ++i) assert(out[i] == car[i]);
  assert(out[7] == 0xFEu); ++checks;
  assert(sruPayloadMatchesCarPure(out, car)); ++checks;
  assert(!sruPayloadMatchesCarPure(stock, car)); ++checks;
  // 车辆经度为负（bit 56 = 1）时，bit 0 必须跟车辆，而不是原厂。
  sruEncodeCoordsPure(stock, 31200000, 122000000, 0xFEu);
  sruEncodeCoordsPure(car, 31123456, -121987654, 0x00u);
  assert(car[7] == 0x01u); ++checks;
  sruBuildPatched3dbPure(out, stock, car);
  assert(out[7] == 0xFFu); ++checks;
  const SruCoordsPure patched = sruDecodeCoordsPure(out);
  assert(patched.latMicro == 31123456 && patched.lonMicro == -121987654); ++checks;
  // 原厂 byte7 的 bit1..7 全 0 时，改写帧的 bit1..7 也必须全 0。
  sruEncodeCoordsPure(stock, 31200000, 122000000, 0x00u);
  sruEncodeCoordsPure(car, 31123456, 121987654, 0xFEu);
  sruBuildPatched3dbPure(out, stock, car);
  assert(out[7] == 0x00u); ++checks;

  // 距离：同点为 0；纯纬度差 0.001 度约 111 米；不可信坐标返回 0。
  uint8_t a[8], b[8];
  sruEncodeCoordsPure(a, 31123456, 121987654, 0x00u);
  sruEncodeCoordsPure(b, 31123456, 121987654, 0x00u);
  assert(sruDistanceMetersPure(a, b) == 0u); ++checks;
  sruEncodeCoordsPure(b, 31124456, 121987654, 0x00u);
  assert(sruDistanceMetersPure(a, b) >= 110u && sruDistanceMetersPure(a, b) <= 112u); ++checks;
  sruEncodeCoordsPure(b, 0, 0, 0x00u);
  assert(sruDistanceMetersPure(a, b) == 0u); ++checks;

  // 新鲜度：观测时刻 0 永不算新鲜；无符号差值抗 millis 回绕。
  assert(!sruAgeFreshPure(1000u, 0u, 5000u)); ++checks;
  assert(sruAgeFreshPure(1000u, 1000u, 5000u)); ++checks;
  assert(sruAgeFreshPure(6000u, 1000u, 5000u)); ++checks;
  assert(!sruAgeFreshPure(6001u, 1000u, 5000u)); ++checks;
  assert(sruAgeFreshPure(100u, 0xFFFFFFF0u, 5000u)); ++checks;

  // 状态名。
  assert(std::strcmp(sruStateNamePure(false, true, true, true), "unsupported") == 0); ++checks;
  assert(std::strcmp(sruStateNamePure(true, false, true, true), "off") == 0); ++checks;
  assert(std::strcmp(sruStateNamePure(true, true, true, true), "active") == 0); ++checks;
  assert(std::strcmp(sruStateNamePure(true, true, false, true), "standby") == 0); ++checks;
  assert(std::strcmp(sruStateNamePure(true, true, true, false), "standby") == 0); ++checks;

  // ID 过滤。
  assert(sruFrameIdPure(0x309u) && sruFrameIdPure(0x3DBu) && sruFrameIdPure(0x3DCu)); ++checks;
  assert(!sruFrameIdPure(0x3F8u) && !sruFrameIdPure(0x3DDu)); ++checks;

  printf("PASS: %u summon-range-unlock pure checks\n", checks);
  return 0;
}
