import React, { useMemo, useState } from "react";
import { PlusOutlined, UploadOutlined } from "@ant-design/icons";
import {
  Alert,
  Button,
  Col,
  Descriptions,
  Drawer,
  Form,
  Input,
  Row,
  Select,
  Table,
  Tooltip,
  Upload,
  message,
} from "antd";
import { queryKeys } from "../api/queryKeys";
import { createWorkstation } from "../api/workstationApi";
import { useApiMutation } from "../hooks/useApiMutation";
import { useSiteOptions } from "../hooks/useSiteOptions";
import SiteSelect from "./SiteSelect";
import type { ServerInfo } from "../types/server";
import { ServerStatus } from "../types/server";
import type { BottomScanPos } from "../types/workstation";
import { resolveServerWorkstationVips } from "../utils/serverVip";
import {
  DEFAULT_MONGO_DB_URL,
  buildCreateWorkstationRequest,
  deriveVip,
  deriveWorkstationFields,
  getProductionCodeOptions,
} from "../utils/workstationDefaults";

interface NewWorkstationFormValues {
  name?: string;
  site_id: string;
  production_code: string;
  workstation_number: number;
  mongo_db_url: string;
  bottom_scan_pos: BottomScanPos;
  description?: string;
  config_json?: string;
}

interface NewWorkstationComponentProps {
  server: ServerInfo;
}

const WORKSTATION_NUMBER_OPTIONS = [1, 2, 3, 4].map((n) => ({
  value: n,
  label: String(n),
}));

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

const BOTTOM_SCAN_OPTIONS = [
  { value: "HEAD", label: "前端 (HEAD)" },
  { value: "TAIL", label: "末端 (TAIL)" },
];

const NewWorkstationComponent: React.FC<NewWorkstationComponentProps> = ({
  server,
}) => {
  const [open, setOpen] = useState(false);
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
    name: workstationName,
    site_id: siteId,
    production_code: productionCode,
    workstation_number: workstationNumber,
    bottom_scan_pos: bottomScanPos,
    mongo_db_url: mongoDbUrl,
  } = formValues;

  const disabledReason = useMemo(() => {
    if (server.status !== ServerStatus.ONLINE) {
      return "服务器离线，无法添加工位";
    }
    if (heldWorkstationVips.length === 0) {
      return "服务器未持有可用于工位的VIP（需在运行中持有配置内的 .10/.11VIP）";
    }
    return undefined;
  }, [server.status, heldWorkstationVips.length]);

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
    if (
      !productionCode ||
      !workstationNumber ||
      !bottomScanPos ||
      !mongoDbUrl
    ) {
      return null;
    }
    return deriveWorkstationFields({
      name: workstationName,
      server_name: server.name,
      production_code: productionCode,
      workstation_number: workstationNumber,
      bottom_scan_pos: bottomScanPos,
      mongo_db_url: mongoDbUrl,
    });
  }, [
    workstationName,
    server.name,
    productionCode,
    workstationNumber,
    bottomScanPos,
    mongoDbUrl,
  ]);

  const mutation = useApiMutation({
    mutationFn: createWorkstation,
    successMessage: "创建工位成功",
    invalidateKeys: queryKeys.workstations,
    onSuccess: () => {
      form.resetFields();
      setOpen(false);
    },
  });

  const showDrawer = () => {
    const productionCode = productionCodeOptions[0]?.productionCode;
    form.setFieldsValue({
      site_id: server.site_id,
      production_code: productionCode,
      workstation_number: getAvailableWorkstationNumbers(
        productionCode,
        heldWorkstationVips,
      )[0],
      mongo_db_url: DEFAULT_MONGO_DB_URL,
      bottom_scan_pos: "TAIL",
    });
    setOpen(true);
  };

  const handleSubmit = async () => {
    try {
      const values = await form.validateFields();
      if (!selectedSiteName) {
        message.error("请选择场地");
        return;
      }
      // 兜底校验：推导 VIP 必须被服务器实际持有，防止绕过选项过滤
      // 创建出无人托管的孤儿工位
      const derivedVip = deriveVip(
        values.production_code,
        values.workstation_number,
      );
      if (!heldWorkstationVips.includes(derivedVip)) {
        message.error(`工位 VIP ${derivedVip} 未被该服务器持有，无法创建`);
        return;
      }
      mutation.mutate(
        buildCreateWorkstationRequest({
          name: values.name,
          site_id: values.site_id,
          site_name: selectedSiteName,
          server_name: server.name,
          server_id: server.id,
          production_code: values.production_code,
          workstation_number: values.workstation_number,
          bottom_scan_pos: values.bottom_scan_pos,
          mongo_db_url: values.mongo_db_url,
          description: values.description,
          config_json: values.config_json,
        }),
      );
    } catch {
      // 校验失败时 antd 已在表单内联展示错误
    }
  };

  return (
    <>
      <Tooltip title={disabledReason}>
        <span>
          <Button
            type="link"
            size="small"
            onClick={showDrawer}
            icon={<PlusOutlined />}
            loading={mutation.isPending}
            disabled={disabledReason !== undefined}
          >
            添加工位
          </Button>
        </span>
      </Tooltip>
      <Drawer
        title={`为 ${server.name} 添加工位`}
        size="large"
        onClose={() => setOpen(false)}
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
                <SiteSelect
                  withRegionDetail
                  disabled={Boolean(server.site_id)}
                />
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
                    form.setFieldValue(
                      "workstation_number",
                      getAvailableWorkstationNumbers(
                        productionCode,
                        heldWorkstationVips,
                      )[0],
                    );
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
                />
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                name="bottom_scan_pos"
                label="底扫位置"
                rules={[{ required: true, message: "请选择底扫位置" }]}
              >
                <Select options={BOTTOM_SCAN_OPTIONS} />
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item name="name" label="工位名称">
                <Input placeholder="留空自动推导" />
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

          {derived ? (
            <>
              <Descriptions
                title="自动推导预览"
                size="small"
                column={2}
                bordered
                style={{ marginBottom: 16 }}
              >
                <Descriptions.Item label="工位名称">
                  {derived.name}
                </Descriptions.Item>
                <Descriptions.Item label="VIP">{derived.vip}</Descriptions.Item>
                <Descriptions.Item label="ROS_DOMAIN_ID">
                  {derived.ros_domain_id}
                </Descriptions.Item>
                <Descriptions.Item label="BACKEND_PORT">
                  {derived.backend_port}
                </Descriptions.Item>
                <Descriptions.Item label="AUTH_SERVICE_PORT">
                  {derived.auth_service_port}
                </Descriptions.Item>
                <Descriptions.Item label="MONGO_DB_NAME">
                  {derived.mongo_db_name}
                </Descriptions.Item>
              </Descriptions>
              <Table
                size="small"
                pagination={false}
                rowKey={(row) => `${row.node_name}:${row.key}`}
                style={{ marginBottom: 16 }}
                columns={[
                  { title: "node", dataIndex: "node_name", width: 140 },
                  { title: "key", dataIndex: "key" },
                  { title: "value", dataIndex: "value", width: 160 },
                  { title: "type", dataIndex: "type", width: 60 },
                ]}
                dataSource={derived.params}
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
    </>
  );
};

export default NewWorkstationComponent;
