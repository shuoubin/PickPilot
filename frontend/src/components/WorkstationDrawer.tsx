import React, { useEffect, useMemo, useRef, useState } from "react";
import { ThunderboltOutlined, UploadOutlined } from "@ant-design/icons";
import {
  Alert,
  App,
  Button,
  Col,
  Drawer,
  Form,
  Input,
  Row,
  Select,
  Table,
  Typography,
  Upload,
} from "antd";
import type { TableColumnsType } from "antd";
import { queryKeys } from "../api/queryKeys";
import { createWorkstation } from "../api/workstationApi";
import { useApiMutation } from "../hooks/useApiMutation";
import { useSiteOptions } from "../hooks/useSiteOptions";
import SiteSelect from "./SiteSelect";
import type { ServerInfo } from "../types/server";
import type { Param } from "../types/workstation";
import { resolveServerWorkstationVips } from "../utils/serverVip";
import {
  buildCreateWorkstationRequest,
  deriveVip,
  deriveWorkstationFields,
  deriveWorkstationName,
  getProductionCodeOptions,
  paramIdentity,
  validateParamValue,
  validateRosDomainId,
  validateWorkstationName,
  validateWorkstationVip,
} from "../utils/workstationDefaults";

interface NewWorkstationFormValues {
  name?: string;
  site_id: string;
  production_code: string;
  workstation_number: number;
  mongo_db_url: string;
  description?: string;
  config_json?: string;
}

interface WorkstationDrawerProps {
  server: ServerInfo;
  open: boolean;
  onClose: () => void;
}

const WORKSTATION_NUMBER_OPTIONS = [1, 2, 3, 4].map((n) => ({
  value: n,
  label: String(n),
}));

type PreviewFieldKey = "vip" | "ros_domain_id";

interface PreviewFieldRow {
  id: PreviewFieldKey;
  label: string;
  value: string;
}

interface PreviewParamRow extends Param {
  id: string;
}

interface PreviewEdits {
  vip?: string;
  ros_domain_id?: string;
  params: Record<string, string>;
}

const EMPTY_PREVIEW_EDITS: PreviewEdits = { params: {} };

interface EditableValueCellProps {
  value: string;
  error?: string;
  onChange: (value: string) => void;
}

const EditableValueCell: React.FC<EditableValueCellProps> = ({
  value,
  error,
  onChange,
}) => (
  <div>
    <Input
      size="small"
      value={value}
      status={error ? "error" : undefined}
      onChange={(event) => onChange(event.target.value)}
    />
    {error ? (
      <div style={{ color: "#ff4d4f", fontSize: 12, marginTop: 4 }}>
        {error}
      </div>
    ) : null}
  </div>
);

// 工位号可用性：1/2 → .10、3/4 → .11（deriveVip 推导），仅当推导出的 VIP
// 被服务器实际持有时该工位号可选，避免创建出无人托管的孤儿工位
const getAvailableWorkstationNumbers = (
  productionCode: string | undefined,
  heldVips: string[],
): number[] => {
  if (!productionCode) {
    return [];
  }
  const heldVipSet = new Set(heldVips);
  return WORKSTATION_NUMBER_OPTIONS.map((option) => option.value).filter(
    (number) => heldVipSet.has(deriveVip(productionCode, number)),
  );
};

const WorkstationDrawer: React.FC<WorkstationDrawerProps> = ({
  server,
  open,
  onClose,
}) => {
  const { message } = App.useApp();
  const [form] = Form.useForm<NewWorkstationFormValues>();

  const sites = useSiteOptions();

  const heldWorkstationVips = useMemo(
    () => resolveServerWorkstationVips(server),
    [server],
  );

  const productionCodeOptions = useMemo(
    () => getProductionCodeOptions(heldWorkstationVips),
    [heldWorkstationVips],
  );

  // 单次订阅整个表单（字段值为空时未填，按 Partial 对待）
  const formValues: Partial<NewWorkstationFormValues> =
    (Form.useWatch([], form) as
      | Partial<NewWorkstationFormValues>
      | undefined) ?? {};

  const {
    site_id: siteId,
    production_code: productionCode,
    workstation_number: workstationNumber,
  } = formValues;

  // 打开瞬间初始化表单：初始值依赖服务器当前状态，只在打开动作发生的
  // 那一次渲染后取值，避免填写过程中被服务器数据更新（如 ws 推送）重置
  const prevOpenRef = useRef(open);
  useEffect(() => {
    if (open && !prevOpenRef.current) {
      const productionCode = productionCodeOptions[0]?.productionCode;
      const workstationNumber = getAvailableWorkstationNumbers(
        productionCode,
        heldWorkstationVips,
      )[0];
      form.setFieldsValue({
        site_id: server.site_id,
        production_code: productionCode,
        workstation_number: workstationNumber,
        name:
          workstationNumber === undefined
            ? undefined
            : deriveWorkstationName(server.name, workstationNumber),
      });
    }
    prevOpenRef.current = open;
  });

  const selectedSiteName = useMemo(() => {
    const match = sites.find((site) => site.id === siteId);
    if (match) {
      return match.site_name;
    }
    if (siteId && server.site_id === siteId && server.site_name) {
      return server.site_name;
    }
    return "";
  }, [siteId, sites, server.site_id, server.site_name]);

  // 工位号选项按当前网段 + 服务器实际持有的 VIP 过滤，标签附带推导 VIP
  const workstationNumberOptions = useMemo(() => {
    if (!productionCode) {
      return [];
    }
    return getAvailableWorkstationNumbers(
      productionCode,
      heldWorkstationVips,
    ).map((number) => ({
      value: number,
      label: `${number}（VIP ${deriveVip(productionCode, number)}）`,
    }));
  }, [productionCode, heldWorkstationVips]);

  const derived = useMemo(() => {
    if (!productionCode || !workstationNumber) {
      return null;
    }
    return deriveWorkstationFields({
      server_name: server.name,
      production_code: productionCode,
      workstation_number: workstationNumber,
    });
  }, [server.name, productionCode, workstationNumber]);

  const [previewEdits, setPreviewEdits] =
    useState<PreviewEdits>(EMPTY_PREVIEW_EDITS);

  useEffect(() => {
    setPreviewEdits(EMPTY_PREVIEW_EDITS);
  }, [derived]);

  const preview = useMemo(() => {
    if (!derived) {
      return null;
    }
    const fields = {
      vip: previewEdits.vip ?? derived.vip,
      ros_domain_id:
        previewEdits.ros_domain_id ?? String(derived.ros_domain_id),
    };
    const params: PreviewParamRow[] = derived.params.map((param) => {
      const id = paramIdentity(param.node_name, param.key);
      return {
        ...param,
        id,
        value: previewEdits.params[id] ?? param.value,
      };
    });
    return { fields, params };
  }, [derived, previewEdits]);

  const previewErrors = useMemo(() => {
    const fieldErrors: Partial<Record<PreviewFieldKey, string>> = {};
    const paramErrors: Record<string, string> = {};
    if (preview) {
      const vipError = validateWorkstationVip(
        preview.fields.vip,
        heldWorkstationVips,
      );
      if (vipError) {
        fieldErrors.vip = vipError;
      }
      const rosError = validateRosDomainId(preview.fields.ros_domain_id);
      if (rosError) {
        fieldErrors.ros_domain_id = rosError;
      }
      for (const param of preview.params) {
        const error = validateParamValue(param.type, param.value);
        if (error) {
          paramErrors[param.id] = error;
        }
      }
    }
    return { fieldErrors, paramErrors };
  }, [preview, heldWorkstationVips]);

  const previewFieldRows = useMemo<PreviewFieldRow[]>(
    () =>
      preview
        ? [
            { id: "vip", label: "VIP", value: preview.fields.vip },
            {
              id: "ros_domain_id",
              label: "ROS_DOMAIN_ID",
              value: preview.fields.ros_domain_id,
            },
          ]
        : [],
    [preview],
  );

  const updateFieldEdit = (key: PreviewFieldKey, value: string) => {
    setPreviewEdits((prev) => ({ ...prev, [key]: value }));
  };

  const updateParamEdit = (id: string, value: string) => {
    setPreviewEdits((prev) => ({
      ...prev,
      params: { ...prev.params, [id]: value },
    }));
  };

  const mutation = useApiMutation({
    mutationFn: createWorkstation,
    successMessage: "创建工位成功",
    invalidateKeys: queryKeys.workstations,
    onSuccess: () => {
      form.resetFields();
      setPreviewEdits(EMPTY_PREVIEW_EDITS);
      onClose();
    },
  });

  const handleSubmit = async () => {
    try {
      const values = await form.validateFields();
      if (!selectedSiteName) {
        message.error("请选择场地");
        return;
      }
      if (!preview) {
        message.error("请先补全推导所需的表单信息");
        return;
      }
      if (
        Object.keys(previewErrors.fieldErrors).length > 0 ||
        Object.keys(previewErrors.paramErrors).length > 0
      ) {
        message.error("推导参数中存在无效值，请修正后再提交");
        return;
      }
      mutation.mutate(
        buildCreateWorkstationRequest(
          {
            name: values.name,
            site_id: values.site_id,
            site_name: selectedSiteName,
            server_name: server.name,
            server_id: server.id,
            production_code: values.production_code,
            workstation_number: values.workstation_number,
            mongo_db_url: values.mongo_db_url,
            description: values.description,
            config_json: values.config_json,
          },
          {
            vip: preview.fields.vip,
            ros_domain_id: Number(preview.fields.ros_domain_id),
            paramValues: Object.fromEntries(
              preview.params.map((param) => [param.id, param.value]),
            ),
          },
        ),
      );
    } catch {
      // 校验失败时 antd 已在表单内联展示错误
    }
  };

  const previewFieldColumns: TableColumnsType<PreviewFieldRow> = [
    { title: "field", dataIndex: "label", width: 140 },
    {
      title: "value",
      dataIndex: "value",
      render: (_: unknown, row: PreviewFieldRow) => (
        <EditableValueCell
          value={row.value}
          error={previewErrors.fieldErrors[row.id]}
          onChange={(value) => updateFieldEdit(row.id, value)}
        />
      ),
    },
  ];

  const previewParamColumns: TableColumnsType<PreviewParamRow> = [
    { title: "node", dataIndex: "node_name", width: 140 },
    { title: "key", dataIndex: "key" },
    {
      title: "value",
      dataIndex: "value",
      width: 220,
      render: (_: unknown, row: PreviewParamRow) => (
        <EditableValueCell
          value={row.value}
          error={previewErrors.paramErrors[row.id]}
          onChange={(value) => updateParamEdit(row.id, value)}
        />
      ),
    },
    { title: "type", dataIndex: "type", width: 60 },
  ];

  return (
    <Drawer
      title={`为 ${server.name} 添加工位`}
      size="large"
      onClose={onClose}
      open={open}
      styles={{
        body: {
          paddingBottom: 80,
        },
      }}
      extra={
        <Button
          onClick={handleSubmit}
          type="primary"
          loading={mutation.isPending}
        >
          确定
        </Button>
      }
      footer={
        mutation.isError ? (
          <Alert
            message="操作失败"
            description={mutation.error.message}
            type="error"
            closable
            showIcon
          />
        ) : null
      }
    >
      <Form form={form} layout="vertical">
        <Row gutter={16}>
          <Col span={12}>
            <Form.Item
              name="site_id"
              label="场地"
              rules={[{ required: true, message: "请选择场地" }]}
            >
              <SiteSelect withRegionDetail disabled={Boolean(server.site_id)} />
            </Form.Item>
          </Col>
          <Col span={12}>
            <Form.Item
              name="production_code"
              label="产线网段"
              rules={[{ required: true, message: "请选择产线网段" }]}
            >
              <Select
                placeholder="请选择服务器持有的VIP对应网段"
                options={productionCodeOptions.map((opt) => ({
                  value: opt.productionCode,
                  label: opt.label,
                }))}
                onChange={(productionCode: string) => {
                  // 切换网段后可用工位号随之变化，重置为新网段下第一个可用工位号
                  const nextNumber = getAvailableWorkstationNumbers(
                    productionCode,
                    heldWorkstationVips,
                  )[0];
                  form.setFieldsValue({
                    workstation_number: nextNumber,
                    name:
                      nextNumber === undefined
                        ? undefined
                        : deriveWorkstationName(server.name, nextNumber),
                  });
                }}
              />
            </Form.Item>
          </Col>
        </Row>
        <Row gutter={16}>
          <Col span={12}>
            <Form.Item
              name="workstation_number"
              label="工位号"
              rules={[{ required: true, message: "请选择工位号" }]}
            >
              <Select
                placeholder="请选择工位号"
                options={workstationNumberOptions}
                onChange={(nextNumber: number) =>
                  form.setFieldValue(
                    "name",
                    deriveWorkstationName(server.name, nextNumber),
                  )
                }
              />
            </Form.Item>
          </Col>
          <Col span={12}>
            <Form.Item
              name="name"
              label="工位名称"
              rules={[
                {
                  required: true,
                  validator: (_, value: string | undefined) => {
                    const error = validateWorkstationName(value ?? "");
                    return error
                      ? Promise.reject(new Error(error))
                      : Promise.resolve();
                  },
                },
              ]}
            >
              <Input />
            </Form.Item>
          </Col>
        </Row>
        <Form.Item
          name="mongo_db_url"
          label="MONGO_DB_URL"
          rules={[{ required: true, message: "请输入MONGO_DB_URL" }]}
        >
          <Input placeholder="请输入MONGO_DB_URL" />
        </Form.Item>
        <Form.Item name="description" label="描述">
          <Input placeholder="可选，工位描述" />
        </Form.Item>

        {preview ? (
          <>
            <div
              style={{
                display: "flex",
                alignItems: "center",
                gap: 8,
                marginBottom: 8,
              }}
            >
              <Typography.Text strong>参数编辑</Typography.Text>
              <Button
                size="small"
                icon={<ThunderboltOutlined />}
                onClick={() => {
                  setPreviewEdits(EMPTY_PREVIEW_EDITS);
                  if (workstationNumber) {
                    form.setFieldValue(
                      "name",
                      deriveWorkstationName(server.name, workstationNumber),
                    );
                  }
                }}
              >
                自动推导
              </Button>
            </div>
            <Table<PreviewFieldRow>
              size="small"
              pagination={false}
              rowKey="id"
              style={{ marginBottom: 16 }}
              columns={previewFieldColumns}
              dataSource={previewFieldRows}
            />
            <Table<PreviewParamRow>
              size="small"
              pagination={false}
              rowKey="id"
              style={{ marginBottom: 16 }}
              columns={previewParamColumns}
              dataSource={preview.params}
            />
          </>
        ) : null}

        <Form.Item name="config_json" label="初始化参数 (JSON文本)">
          <Input.TextArea
            rows={6}
            placeholder="可选，请输入JSON格式的初始化参数，如果不填则使用默认配置"
          />
        </Form.Item>
        <Upload
          beforeUpload={(file) => {
            const reader = new FileReader();
            reader.onload = (e) => {
              form.setFieldsValue({
                config_json: e.target?.result as string,
              });
            };
            reader.readAsText(file);
            return false;
          }}
          showUploadList={false}
        >
          <Button icon={<UploadOutlined />}>上传JSON文件</Button>
        </Upload>
      </Form>
    </Drawer>
  );
};

export default WorkstationDrawer;
