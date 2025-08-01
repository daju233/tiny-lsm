for i in {1..50}; do
    echo "===== Run $i ====="
    xmake run test_block --gtest_filter=BlockTest.IteratorTest
done
