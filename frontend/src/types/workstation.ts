/** 底扫位置：HEAD=前端，TAIL=末端 */
export type BottomScanPos = "HEAD" | "TAIL";

export interface WorkstationInfo {
  workstation_id: string;
  name: string;
  site_id: string;
  site_name?: string;
  vip: string;
  envs?: string[];
  description?: string;
  /** 最后一次人工部署成功的 necessi 版本 */
  last_version?: string;
}

export interface GetWorkstationsResponse {
  workstations: WorkstationInfo[];
}

export interface Param {
  node_name: string;
  key: string;
  value: string;
  type: number;
}

export interface CreateWorkstationRequest {
  name: string;
  site_id: string;
  site_name?: string;
  envs: string[];
  vip: string;
  /** 路由键：创建命令按 server 主题下发到该服务器 */
  server_id: string;
  params: Param[];
  description?: string;
  config_json?: string;
}

export interface CreateWorkstationResponse {
  workstation_id?: string;
  message?: string;
}

export interface DeleteWorkstationRequest {
  workstation_id: string;
}

export interface DeleteWorkstationResponse {
  workstation_id?: string;
  message?: string;
}
