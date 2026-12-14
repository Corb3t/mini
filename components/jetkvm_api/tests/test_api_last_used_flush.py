#!/usr/bin/env python3

from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[3]
API_C = (REPO_ROOT / "components/jetkvm_api/jetkvm_api.c").read_text()
HTTP_C = (REPO_ROOT / "components/webrtc_transport/api_http.c").read_text()

auth_start = API_C.index("bool jetkvm_api_authenticate(")
auth_end = API_C.index("void jetkvm_api_flush_last_used(void)", auth_start)
auth_body = API_C[auth_start:auth_end]
assert "save(" not in auth_body, "jetkvm_api_authenticate must not write NVS on httpd"
assert "token->last_used_at = now;" in auth_body

flush_end = API_C.index("static bool check_access(", auth_end)
flush_body = API_C[auth_end:flush_end]
assert "jetkvm_api_last_used_needs_save(" in flush_body
assert "save(&s_tokens)" in flush_body

run_job_start = HTTP_C.index("static void run_job(")
run_job_end = HTTP_C.index("static void api_task(", run_job_start)
run_job_body = HTTP_C[run_job_start:run_job_end]
complete_at = run_job_body.index("httpd_req_async_handler_complete(")
flush_at = run_job_body.index("jetkvm_api_flush_last_used();")
restart_at = run_job_body.index("esp_restart();")
assert complete_at < flush_at < restart_at

handler_start = HTTP_C.index("static esp_err_t api_handler(")
assert "jetkvm_api_flush_last_used" not in HTTP_C[handler_start:]

print("JetKVM API last_used deferred flush boundary: OK")
