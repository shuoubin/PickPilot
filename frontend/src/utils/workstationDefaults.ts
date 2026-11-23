import type { CreateWorkstationRequest, Param } from "../types/workstation";
import {
  getIpv4LastOctet,
  isAllowedVipLastOctet,
  VIP_FORMAT_INVALID_MESSAGE,
  VIP_LAST_OCTET_RULE_MESSAGE,
} from "./vipValidation";

export const DEFAULT_MONGO_DB_NAME = "necessi";

export interface WorkstationDeriveInput {
  name?: string;
  site_id: string;
  site_name: string;
  server_name: string;
  server_id: string;
  production_code: string;
  workstation_number: number;
  mongo_db_url: string;
  description?: string;
  config_json?: string;
}

export interface DerivedWorkstationFields {
  name: string;
  vip: string;
  ros_domain_id: number;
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
  if (getIpv4LastOctet(vip) === null) {
    return null;
  }
  return parts.slice(0, 3).join(".");
}

export interface ProductionCodeOption {
  productionCode: string;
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
        label: `${productionCode} (${sortedVips.join(", ")})`,
      };
    });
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
    "server_name" | "production_code" | "workstation_number"
  >,
): DerivedWorkstationFields {
  const n = input.workstation_number;
  const slot = workstationSlot(n);
  const groupOffset = ((n - 1) % 4) * 5;

  const name = deriveWorkstationName(input.server_name, n);
  const vip = deriveVip(input.production_code, n);
  const ros_domain_id = 200 + n;

  const plcPort = 9901 + slot * 10;
  const controlPort = 9902 + slot * 10;
  const rgbdIp = `${input.production_code}.${101 + groupOffset}`;
  const rgbIp = `${input.production_code}.${100 + groupOffset}`;
  const robotIp = `${input.production_code}.${81 + ((n - 1) % 4)}`;
  const plcIp = `${input.production_code}.99`;

  const envs = [`ROS_DOMAIN_ID=${ros_domain_id}`];

  const params: Param[] = [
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
    envs,
    params,
  };
}

/** 参数在预览/覆盖中的唯一标识 */
export function paramIdentity(nodeName: string, key: string): string {
  return `${nodeName}:${key}`;
}

export interface WorkstationDeriveOverrides {
  vip?: string;
  ros_domain_id?: number;
  paramValues?: Record<string, string>;
}

export const PARAM_TYPE_LABELS: Record<number, string> = {
  0: "字符串",
  1: "浮点数",
  2: "整数",
  3: "字符串数组",
  4: "数值数组",
  5: "布尔值",
};

export function validateWorkstationName(name: string): string | null {
  const value = name.trim();
  if (!value) {
    return "工位名称不能为空";
  }
  if (/[^\x20-\x7E]/.test(value)) {
    return "工位名称不能包含非ASCII字符";
  }
  return null;
}

export function validateRosDomainId(value: string): string | null {
  const trimmed = value.trim();
  const parsed = Number(trimmed);
  if (!/^\d+$/.test(trimmed) || parsed < 0 || parsed > 232) {
    return "请输入0-232的整数";
  }
  return null;
}

export function validateWorkstationVip(
  vip: string,
  heldVips: string[],
): string | null {
  const value = vip.trim();
  if (!value) {
    return "VIP不能为空";
  }
  if (getIpv4LastOctet(value) === null) {
    return VIP_FORMAT_INVALID_MESSAGE;
  }
  if (!isAllowedVipLastOctet(value)) {
    return VIP_LAST_OCTET_RULE_MESSAGE;
  }
  if (!heldVips.includes(value)) {
    return "VIP未被该服务器持有";
  }
  return null;
}

export function validateParamValue(
  type: number,
  rawValue: string,
): string | null {
  const value = rawValue.trim();
  switch (type) {
    case 0:
      return value ? null : "值不能为空";
    case 1:
      return value !== "" && Number.isFinite(Number(value))
        ? null
        : "请输入有效数字";
    case 2:
      return /^-?\d+$/.test(value) ? null : "请输入整数";
    case 3:
    case 4: {
      let parsed: unknown;
      try {
        parsed = JSON.parse(value);
      } catch {
        return "请输入合法的JSON数组";
      }
      if (!Array.isArray(parsed)) {
        return "请输入合法的JSON数组";
      }
      if (type === 3) {
        return parsed.every((item) => typeof item === "string")
          ? null
          : "数组元素必须为字符串";
      }
      return parsed.every(
        (item) => typeof item === "number" && Number.isFinite(item),
      )
        ? null
        : "数组元素必须为数字";
    }
    case 5:
      return value === "true" || value === "false"
        ? null
        : "请输入 true 或 false";
    default:
      return value ? null : "值不能为空";
  }
}

export function buildCreateWorkstationRequest(
  input: WorkstationDeriveInput,
  overrides?: WorkstationDeriveOverrides,
): CreateWorkstationRequest {
  const derived = deriveWorkstationFields(input);
  const name = input.name?.trim() || derived.name;
  const vip = overrides?.vip?.trim() || derived.vip;
  const rosDomainId = overrides?.ros_domain_id ?? derived.ros_domain_id;
  const envs = derived.envs.map((env) =>
    env.startsWith("ROS_DOMAIN_ID=") ? `ROS_DOMAIN_ID=${rosDomainId}` : env,
  );
  envs.push(`MONGO_DB_URL=${input.mongo_db_url}`);
  envs.push(`MONGO_DB_NAME=${DEFAULT_MONGO_DB_NAME}`);
  const params = derived.params.map((param) => {
    const overrideValue =
      overrides?.paramValues?.[paramIdentity(param.node_name, param.key)];
    return overrideValue === undefined
      ? param
      : { ...param, value: overrideValue };
  });
  // production_code / workstation_number 仅用于前端推导 envs/params，不下发不存储
  const req: CreateWorkstationRequest = {
    name,
    site_id: input.site_id,
    site_name: input.site_name,
    vip,
    server_id: input.server_id,
    envs,
    params,
  };
  if (input.description) {
    req.description = input.description;
  }
  if (input.config_json) {
    req.config_json = input.config_json;
  }
  return req;
}
