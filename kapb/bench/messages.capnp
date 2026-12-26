@0xc2a5d3f1b7e94c60;

using Cxx = import "/capnp/c++.capnp";
$Cxx.namespace("bench_capnp");

enum Kind {
  none @0;
  key @1;
  button @2;
  move @3;
  scroll @4;
}

struct Event {
  time @0 :UInt64;
  kind @1 :Kind;
  code @2 :UInt16;
  x @3 :Int32;
  y @4 :Int32;
}

struct Input {
  session @0 :UInt64;
  events @1 :List(Event);
}

struct Video {
  session @0 :UInt64;
  frame @1 :UInt64;
  index @2 :UInt16;
  count @3 :UInt16;
  keyframe @4 :Bool;
  data @5 :Data;
}

struct Introduction {
  version @0 :UInt32;
  device @1 :Data;
  key @2 :Data;
  name @3 :Text;
  system @4 :Text;
}
