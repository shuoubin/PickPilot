"use client";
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
  Space,
  Table,
  Upload,
  message,
  Select,
  Tooltip,
} from "antd";
import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query";
import { createWorkstation, getSites } from "../api/MonitorAPI";
import type { BottomScanPos } from "../types/productionReport";
import type { ServerInfo } from "../types/server";
import { ServerStatus } from "../types/server";
import {
  DEFAULT_MONGO_DB_NAME,
  DEFAULT_MONGO_DB_URL,
  buildCreateWorkstationRequest,
  deriveWorkstationFields,
  getProductionCodeOptions,
  matchingWorkstationNumbersForSegment,
} from "../utils/workstationDefaults";
import { resolveServerWorkstationVips } from "../utils/serverVip";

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
  existingWorkstationCount?: number;
}

const NewWorkstationComponent: React.FC<NewWorkstationComponentProps> = ({
  server,
  existingWorkstationCount = 0,
}) => {
  const queryClient = useQueryClient();
  const [open, setOpen] = useState(false);
  const [form] = Form.useForm<NewWorkstationFormValues>();

  const heldWorkstationVips = useMemo(
    () => resolveServerWorkstationVips(server),
    [server],
  );

  const productionCodeOptions = useMemo(
    () => getProductionCodeOptions(heldWorkstationVips),
    [heldWorkstationVips],
  );

  const hasAnyValidSlot = useMemo(
    () =>
      productionCodeOptions.some(
        (opt) =>
          matchingWorkstationNumbersForSegment(opt.productionCode, opt.vips)
            .length > 0,
      ),
    [productionCodeOptions],
  );

  const workstationName = Form.useWatch("name", form);
  const siteId = Form.useWatch("site_id", form);
  const productionCode = Form.useWatch("production_code", form);
  const workstationNumber = Form.useWatch("workstation_number", form);
  const bottomScanPos = Form.useWatch("bottom_scan_pos", form);
  const mongoDbUrl = Form.useWatch("mongo_db_url", form);

  const selectedProductionOption = useMemo(
    () =>
      productionCodeOptions.find(
        (opt) => opt.productionCode === productionCode,
      ),
    [productionCodeOptions, productionCode],
  );

  const validWorkstationNumbers = useMemo(() => {
    if (!selectedProductionOption) {
      return [];
    }
    return matchingWorkstationNumbersForSegment(
      selectedProductionOption.productionCode,
      selectedProductionOption.vips,
    );
  }, [selectedProductionOption]);

  const isButtonDisabled =
    server.status !== ServerStatus.ONLINE ||
    productionCodeOptions.length === 0 ||
    !hasAnyValidSlot ||
    existingWorkstationCount >= 4;

  const disabledReason = useMemo(() => {
    if (server.status !== ServerStatus.ONLINE) {
      return "服务器离线，无法添加工位";
    }
    if (heldWorkstationVips.length === 0) {
      return "服务器未持有可用于工位的VIP（需在运行中持有配置内的 .10/.11VIP）";
    }
    if (!hasAnyValidSlot) {
      return "当前VIP与工位网段不匹配";
    }
    if (existingWorkstationCount >= 4) {
      return "该服务器下工位已达上限（4 个）";
    }
    return undefined;
  }, [
    server.status,
    heldWorkstationVips.length,
    hasAnyValidSlot,
    existingWorkstationCount,
  ]);

  const { data: sitesData, isLoading: sitesLoading } = useQuery({
    queryKey: ["sites"],
    queryFn: getSites,
    enabled: open,
  });

  const siteOptions = useMemo(
    () =>
      (sitesData?.sites ?? []).map((site) => ({
        value: site.id,
        label: `${site.site_name} (${site.region || site.country || site.customer_id})`,
        site_name: site.site_name,
      })),
    [sitesData],
  );

  const selectedSiteName = useMemo(() => {
    const match = siteOptions.find((opt) => opt.value === siteId);
    if (match?.site_name) {
      return match.site_name;
    }
    if (siteId && server.site_id === siteId && server.site_name) {
      return server.site_name;
    }
    return "";
  }, [siteId, siteOptions, server.site_id, server.site_name]);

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

  const mutation = useMutation({
    mutationFn: createWorkstation,
    onSuccess: () => {
      message.success("创建工位成功");
      form.resetFields();
      setOpen(false);
    },
    onError: (error) => {
      console.error("创建工位失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const showDrawer = () => {
    const defaultOption = productionCodeOptions[0];
    const defaultNumbers = defaultOption
      ? matchingWorkstationNumbersForSegment(
          defaultOption.productionCode,
          defaultOption.vips,
        )
      : [];
    form.setFieldsValue({
      site_id: server.site_id,
      production_code: defaultOption?.productionCode,
      workstation_number: defaultNumbers[0] ?? 1,
      mongo_db_url: DEFAULT_MONGO_DB_URL,
      bottom_scan_pos: "TAIL",
    });
    setOpen(true);
  };

  const handleProductionCodeChange = (code: string) => {
    const option = productionCodeOptions.find(
      (opt) => opt.productionCode === code,
    );
    if (!option) {
      return;
    }
    const numbers = matchingWorkstationNumbersForSegment(
      option.productionCode,
      option.vips,
    );
    form.setFieldsValue({ workstation_number: numbers[0] ?? 1 });
  };

  const onClose = () => {
    setOpen(false);
  };

  const handleSubmit = async () => {
    try {
      const values = await form.validateFields();
      if (!selectedSiteName) {
        message.error("请选择场地");
        return;
      }
      const req = buildCreateWorkstationRequest({
        name: values.name,
        site_id: values.site_id,
        site_name: selectedSiteName,
        server_name: server.name,
        production_code: values.production_code,
        workstation_number: values.workstation_number,
        bottom_scan_pos: values.bottom_scan_pos,
        mongo_db_url: values.mongo_db_url,
        description: values.description,
        config_json: values.config_json,
      });
      mutation.mutate(req);
    } catch (error) {
      console.error("验证失败" + error);
    }
  };

  const handleFileUpload = (info: { file: File }) => {
    const reader = new FileReader();
    reader.onload = (e) => {
      const content = e.target?.result as string;
      form.setFieldsValue({ config_json: content });
    };
    reader.readAsText(info.file);
    return false;
  };

  const addButton = (
    <Button
      type="link"
      size="small"
      onClick={showDrawer}
      icon={<PlusOutlined />}
      loading={mutation.isPending}
      disabled={isButtonDisabled}
    >
      添加工位
    </Button>
  );

  return (
    <>
      {disabledReason ? (
        <Tooltip title={disabledReason}>
          <span>{addButton}</span>
        </Tooltip>
      ) : (
        addButton
      )}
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
          <Space>
            <Button
              onClick={handleSubmit}
              type="primary"
              loading={mutation.isPending}
            >
              确定
            </Button>
          </Space>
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
                <Select
                  showSearch
                  optionFilterProp="label"
                  loading={sitesLoading}
                  placeholder="请选择场地"
                  options={siteOptions}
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
                  onChange={handleProductionCodeChange}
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
                  options={validWorkstationNumbers.map((n) => ({
                    value: n,
                    label: String(n),
                  }))}
                />
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item
                name="bottom_scan_pos"
                label="底扫位置"
                rules={[{ required: true, message: "请选择底扫位置" }]}
              >
                <Select
                  options={[
                    { value: "HEAD", label: "前端 (HEAD)" },
                    { value: "TAIL", label: "末端 (TAIL)" },
                  ]}
                />
              </Form.Item>
            </Col>
            <Col span={12}>
              <Form.Item name="name" label="工位名称">
                <Input placeholder="留空自动推导" />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={24}>
              <Form.Item
                name="mongo_db_url"
                label="MONGO_DB_URL"
                rules={[{ required: true, message: "请输入MONGO_DB_URL" }]}
              >
                <Input placeholder="请输入MONGO_DB_URL" />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={24}>
              <Form.Item name="description" label="描述">
                <Input placeholder="可选，工位描述" />
              </Form.Item>
            </Col>
          </Row>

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
                  {DEFAULT_MONGO_DB_NAME}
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

          <Row gutter={16}>
            <Col span={24}>
              <Form.Item name="config_json" label="初始化参数 (JSON文本)">
                <Input.TextArea
                  rows={6}
                  placeholder="可选，请输入JSON格式的初始化参数，如果不填则使用默认配置"
                />
              </Form.Item>
              <Upload
                beforeUpload={(file) => handleFileUpload({ file })}
                showUploadList={false}
              >
                <Button icon={<UploadOutlined />}>上传JSON文件</Button>
              </Upload>
            </Col>
          </Row>
        </Form>
      </Drawer>
    </>
  );
};

export default NewWorkstationComponent;
