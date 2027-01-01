#[test]
fn bridge_service_name_is_stable() {
    assert_eq!(viginity_dynamic_island::notifications::bridge::BRIDGE_SERVICE, "org.viginity.DynamicIsland");
}
