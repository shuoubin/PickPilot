import { Button, Checkbox, Form, Input, InputNumber, Select } from "antd";
import { MinusCircleOutlined, PlusOutlined } from "@ant-design/icons";
import type { ServerInfo } from "../types/server";
import { VipRole } from "../types/server";
import {
  defaultVipConfigFormValues,
  getIpv4LastOctet,
  isAllowedVipLastOctet,
  VIP_FORMAT_INVALID_MESSAGE,
  VIP_LAST_OCTET_RULE_MESSAGE,
} from "../utils/vipValidation";

interface VipConfigListFieldsProps {
  currentServer: ServerInfo | null;
}

const FULL_WIDTH = { width: "100%" };

export default function VipConfigListFields({
  currentServer,
}: VipConfigListFieldsProps) {
  return (
    <Form.List name="vip_configs">
      {(fields, { add, remove }) => (
        <>
          {fields.map(({ key, name, ...restField }) => (
            <div
              key={key}
              style={{
                border: "1px solid #f0f0f0",
                borderRadius: 8,
                padding: 12,
                marginBottom: 12,
              }}
            >
              <div
                style={{
                  display: "flex",
                  justifyContent: "space-between",
                  marginBottom: 8,
                }}
              >
                <strong>VIP #{name + 1}</strong>
                <Button
                  type="text"
                  danger
                  icon={<MinusCircleOutlined />}
                  onClick={() => remove(name)}
                />
              </div>
              <Form.Item
                {...restField}
                name={[name, "role"]}
                label="角色"
                rules={[{ required: true, message: "请选择角色" }]}
              >
                <Select
                  options={[
                    { value: VipRole.MASTER, label: "Master" },
                    { value: VipRole.BACKUP, label: "Backup" },
                  ]}
                />
              </Form.Item>
              <Form.Item
                {...restField}
                name={[name, "virtual_ip"]}
                label="虚拟IP"
                rules={[
                  { required: true, message: "请输入虚拟IP" },
                  {
                    validator: async (_, value: string) => {
                      if (!value) {
                        return;
                      }
                      if (getIpv4LastOctet(value) === null) {
                        throw new Error(VIP_FORMAT_INVALID_MESSAGE);
                      }
                      if (!isAllowedVipLastOctet(value)) {
                        throw new Error(VIP_LAST_OCTET_RULE_MESSAGE);
                      }
                    },
                  },
                ]}
              >
                <Input placeholder="10.0.0.10" />
              </Form.Item>
              <Form.Item
                {...restField}
                name={[name, "prefix_len"]}
                label="前缀长度"
                initialValue={24}
              >
                <InputNumber min={1} max={32} style={FULL_WIDTH} />
              </Form.Item>
              <Form.Item
                {...restField}
                name={[name, "interface_name"]}
                label="网卡"
                rules={[{ required: true, message: "请输入网卡名称" }]}
              >
                <Input placeholder="enp6s0" />
              </Form.Item>
              <Form.Item
                {...restField}
                name={[name, "virtual_router_id"]}
                label="VRID"
                tooltip="VRRP组ID（1-255），同一二层网络内每条VIP需唯一"
              >
                <InputNumber min={1} max={255} style={FULL_WIDTH} />
              </Form.Item>
              <Form.Item
                {...restField}
                name={[name, "priority"]}
                label="优先级"
              >
                <InputNumber min={1} max={255} style={FULL_WIDTH} />
              </Form.Item>
              <Form.Item
                {...restField}
                name={[name, "auth_pass"]}
                label="VRRP密码"
                rules={[{ required: true, message: "请输入VRRP密码" }]}
              >
                <Input.Password />
              </Form.Item>
              <Form.Item
                {...restField}
                name={[name, "nopreempt"]}
                valuePropName="checked"
              >
                <Checkbox>nopreempt（Master 不主动抢占）</Checkbox>
              </Form.Item>
            </div>
          ))}
          <Button
            type="dashed"
            onClick={() =>
              add(defaultVipConfigFormValues(currentServer, fields.length))
            }
            block
            icon={<PlusOutlined />}
          >
            添加 VIP
          </Button>
        </>
      )}
    </Form.List>
  );
}
