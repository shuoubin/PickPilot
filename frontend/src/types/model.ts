/** 模型发布 /api/model/publish 响应：每项对应一台已注册 Agent */
export interface PublishModelAgentResult {
  server_id: string;
  ok: boolean;
  message: string;
}

export interface PublishModelAgentsResponse {
  results: PublishModelAgentResult[];
}
