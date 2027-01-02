# tests/persistence —— 对应 YiCadModel 的 model/io/（原 YiCadPersistence，分层重组 S2 并入
# YiCadModel），以及 base/core/ 的序列化机制
#
# 方案 3.2 第 2 条把往返测试列为投入产出比最高的一类：它一次性锁住整个
# 数据模型的序列化语义，也是阶段 5（Qt 6 迁移）字符编码验证的唯一依靠。

yicad_add_test(persistence
    SOURCES
        test_persistence_roundtrip.cpp
        test_persistence_primitives.cpp
        test_persistence_document.cpp
        test_persistence_filter_registry.cpp
        test_persistence_custom.cpp
        test_object_id.cpp
        test_symbol_table_and_layout.cpp
        test_memento.cpp
        test_undo_manager.cpp
        ../support/SamplePipeEntity.cpp
    LINK YiCadModel
    LABELS "persistence;unit;roundtrip")
