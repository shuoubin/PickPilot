import type { BottomScanPos } from "../types/productionReport";
import type { CreateWorkstationRequest, Param } from "../types/workstation";

export const DEFAULT_MONGO_DB_NAME = "necessi";
export const DEFAULT_MONGO_DB_URL =
  "mongodb://10.0.0.10:27017,10.0.0.11:27017,10.0.0.12:27017/?replicaSet=rs0";

export interface WorkstationDeriveInput {
  name?: string;
  site_id: string;
  site_name: string;
  server_name: string;
  production_code: string;
  workstation_number: number;
  bottom_scan_pos: BottomScanPos;
  mongo_db_url: string;
  description?: string;
  config_json?: string;
}

export interface DerivedWorkstationFields {
  name: string;
  vip: string;
  ros_domain_id: number;
  backend_port: number;
  auth_service_port: number;
  mongo_db_name: string;
  envs: string[];
  params: Param[];
}

/** Slot within a cycle of 4 workstations: 1..4 */
export function workstationSlot(workstationNumber: number): number {
  return ((workstationNumber - 1) % 4) + 1;
}

/** 从完整 IPv4 VIP 取前 24 位产线网段，如 10.0.8.10 → 10.0.8 */
export function deriveProductionCodeFromVip(vip: string): string | null {
  const parts = vip.trim().split(".");
  if (parts.length !== 4) {
    return null;
  }
  const isValid = parts.every((part) => {
    if (!/^\d+$/.test(part)) {
      return false;
    }
    const num = Number(part);
    return num >= 0 && num <= 255;
  });
  if (!isValid) {
    return null;
  }
  return parts.slice(0, 3).join(".");
}

/** 工位号 1–4 中，推导 VIP 与 serverVip 一致的序号 */
export function matchingWorkstationNumbers(
  productionCode: string,
  serverVip: string,
): number[] {
  const matches: number[] = [];
  for (let n = 1; n <= 4; n++) {
    if (deriveVip(productionCode, n) === serverVip) {
      matches.push(n);
    }
  }
  return matches;
}

export interface ProductionCodeOption {
  productionCode: string;
  vips: string[];
  label: string;
}

/** 将持有 VIP 按 /24 分组，生成产线网段选项 */
export function getProductionCodeOptions(
  heldVips: string[],
): ProductionCodeOption[] {
  const byCode = new Map<string, string[]>();
  for (const vip of heldVips) {
    const code = deriveProductionCodeFromVip(vip);
    if (!code) {
      continue;
    }
    if (!byCode.has(code)) {
      byCode.set(code, []);
    }
    byCode.get(code)!.push(vip);
  }
  return [...byCode.entries()]
    .sort(([a], [b]) => a.localeCompare(b))
    .map(([productionCode, vips]) => {
      const sortedVips = vips.sort((a, b) => a.localeCompare(b));
      return {
        productionCode,
        vips: sortedVips,
        label: `${productionCode} (${sortedVips.join(", ")})`,
      };
    });
}

/** 网段内所有持有 VIP 对应的可用工位号（合并去重） */
export function matchingWorkstationNumbersForSegment(
  productionCode: string,
  heldVipsInSegment: string[],
): number[] {
  const numbers = new Set<number>();
  for (const vip of heldVipsInSegment) {
    for (const n of matchingWorkstationNumbers(productionCode, vip)) {
      numbers.add(n);
    }
  }
  return [...numbers].sort((a, b) => a - b);
}

export function deriveVip(
  productionCode: string,
  workstationNumber: number,
): string {
  const workstationIndex = workstationNumber - 1;
  const lastOctet = 10 + Math.floor(workstationIndex / 2);
  return `${productionCode}.${lastOctet}`;
}

export function deriveWorkstationName(
  serverName: string,
  workstationNumber: number,
): string {
  return `${serverName}-${workstationNumber}`;
}

export function deriveWorkstationFields(
  input: Pick<
    WorkstationDeriveInput,
    | "name"
    | "server_name"
    | "production_code"
    | "workstation_number"
    | "bottom_scan_pos"
    | "mongo_db_url"
  >,
): DerivedWorkstationFields {
  const n = input.workstation_number;
  const slot = workstationSlot(n);
  const groupOffset = ((n - 1) % 4) * 5;

  const name =
    input.name?.trim() || deriveWorkstationName(input.server_name, n);
  const vip = deriveVip(input.production_code, n);
  const ros_domain_id = 200 + n;
  const backend_port = 18000 + slot * 10;
  const auth_service_port = 5000 + slot;
  const mongo_db_name = DEFAULT_MONGO_DB_NAME;

  const plcPort = 9901 + slot * 10;
  const controlPort = 9902 + slot * 10;
  const rgbdIp = `${input.production_code}.${101 + groupOffset}`;
  const rgbIp = `${input.production_code}.${100 + groupOffset}`;
  const robotIp = `${input.production_code}.${81 + ((n - 1) % 4)}`;
  const plcIp = `${input.production_code}.99`;

  const envs = [
    `ROS_DOMAIN_ID=${ros_domain_id}`,
    `BACKEND_PORT=${backend_port}`,
    `MONGO_DB_NAME=${mongo_db_name}`,
    `AUTH_SERVICE_PORT=${auth_service_port}`,
    `BOTTOM_SCAN_POS=${input.bottom_scan_pos}`,
    `MONGO_DB_URL=${input.mongo_db_url}`,
  ];

  const params: Param[] = [
    {
      node_name: "watchdog_node",
      key: "backend_port",
      value: String(backend_port),
      type: 2,
    },
    {
      node_name: "plc_node",
      key: "plc_server_port",
      value: String(plcPort),
      type: 2,
    },
    {
      node_name: "plc_node",
      key: "plc_ip",
      value: plcIp,
      type: 0,
    },
    {
      node_name: "control_node",
      key: "robot_semi_control.robot_server_port",
      value: String(controlPort),
      type: 2,
    },
    {
      node_name: "control_node",
      key: "robot_ip",
      value: robotIp,
      type: 0,
    },
    {
      node_name: "sensor_node",
      key: "hik_rgbd_1.camera_ip",
      value: rgbdIp,
      type: 0,
    },
    {
      node_name: "sensor_node",
      key: "hik_rgb_1.camera_ip",
      value: rgbIp,
      type: 0,
    },
  ];

  return {
    name,
    vip,
    ros_domain_id,
    backend_port,
    auth_service_port,
    mongo_db_name,
    envs,
    params,
  };
}

export function buildCreateWorkstationRequest(
  input: WorkstationDeriveInput,
): CreateWorkstationRequest {
  const derived = deriveWorkstationFields(input);
  const req: CreateWorkstationRequest = {
    name: derived.name,
    site_id: input.site_id,
    site_name: input.site_name,
    vip: derived.vip,
    production_code: input.production_code,
    workstation_number: input.workstation_number,
    envs: derived.envs,
    params: derived.params,
  };
  if (input.description) {
    req.description = input.description;
  }
  if (input.config_json) {
    req.config_json = input.config_json;
  }
  return req;
}
