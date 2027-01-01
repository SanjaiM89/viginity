use viginity_dynamic_island::notifications::notification::CloseReason;

#[test]
fn close_reason_spec_values() {
    assert_eq!(CloseReason::Expired.as_u32(), 1);
    assert_eq!(CloseReason::DismissedByUser.as_u32(), 2);
    assert_eq!(CloseReason::Revoked.as_u32(), 3);
}
