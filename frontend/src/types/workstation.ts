import type { ContainerInfo } from "./container";
import type { BottomScanPos } from "./productionReport";

export interface WorkstationInfo {
  id: string;
  name: string;
  description: string;
  vip?: string;
  vport?: number;
  app_link: string;
  container?: ContainerInfo;
  bottom_scan_pos?: BottomScanPos;
}

export interface Param {
  node_name: string;
  key: string;
  value: string;
  type: number;
}

export interface CreateWorkstationRequest {
  name: string;
  description: string;
  vip: string;
  vport: number;
  app_link: string;
  params: Param[];
  envs: string[];
  config_json?: string;
  bottom_scan_pos: BottomScanPos;
}

export interface GetWorkstationResponse {
  workstations: WorkstationInfo[];
}

export interface NecessiVersion {
  version: string;
  is_local: boolean;
}

export interface GetNecessiVersionListRequest {
  workstation_id: string;
}

export interface GetNecessiVersionListResponse {
  list: NecessiVersion[];
  message?: string;
}

export interface PullNecessiVersionRequest {
  workstation_id: string;
  version: string;
}

export interface PullNecessiVersionResponse {
  message?: string;
}
