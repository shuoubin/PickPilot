"use client";
import React, { useState } from "react";
import { PlusOutlined, UploadOutlined } from "@ant-design/icons";
import {
  Alert,
  Button,
  Col,
  Drawer,
  Form,
  Input,
  Row,
  Space,
  InputNumber,
  message,
  Select,
  Upload,
} from "antd";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { createWorkstation } from "../api/MonitorAPI";
import type { BottomScanPos } from "../types/productionReport";
import type { CreateWorkstationRequest } from "../types/workstation";

interface NewWorkstationFormValues {
  name: string;
  description: string;
  vip: string;
  vport: number;
  ros_domain_id: number;
  app_port: number;
  backend_port: number;
  mongo_db_url: string;
  mongo_db_name: string;
  bottom_scan_pos: BottomScanPos;
  config_json?: string;
}

const NewWorkstationComponent: React.FC = () => {
  const queryClient = useQueryClient();
  const [open, setOpen] = useState(false);
  const [form] = Form.useForm();
  const mutation = useMutation({
    mutationFn: createWorkstation,
    onSuccess: () => {
      message.success("创建工作站成功");
    },
    onError: (error) => {
      console.error("创建工作站失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const showDrawer = () => {
    setOpen(true);
  };

  const onClose = () => {
    setOpen(false);
  };

  const handleSubmit = async () => {
    try {
      const values: NewWorkstationFormValues = await form.validateFields();
      const req: CreateWorkstationRequest = {
        name: values.name,
        description: values.description,
        vip: values.vip,
        vport: values.vport,
        app_link: `http://${values.vip}:${values.app_port}`,
        envs: [
          `ROS_DOMAIN_ID=${values.ros_domain_id}`,
          `APP_PORT=${values.app_port}`,
          `BACKEND_PORT=${values.backend_port}`,
          `MONGO_DB_URL=${values.mongo_db_url}`,
          `MONGO_DB_NAME=${values.mongo_db_name}`,
          `BOTTOM_SCAN_POS=${values.bottom_scan_pos}`,
        ],
        params: [
          {
            node_name: "watchdog_node",
            key: "backend_port",
            value: values.backend_port.toString(),
            type: 2,
          },
        ],
      };
      if (values.config_json) {
        req.config_json = values.config_json;
      }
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
    return false; // Prevent automatic upload
  };

  return (
    <>
      <Button
        type="primary"
        onClick={showDrawer}
        icon={<PlusOutlined />}
        loading={mutation.isPending}
      >
        添加
      </Button>
      <Drawer
        title="添加一个工作站"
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
              message="Error"
              description={mutation.error.message}
              type="error"
              closable
              showIcon
            ></Alert>
          ) : (
            <></>
          )
        }
      >
        <Form
          form={form}
          layout="vertical"
          initialValues={{
            vport: 50051,
            ros_domain_id: 200,
            app_port: 5000,
            backend_port: 18010,
            mongo_db_url:
              "mongodb://10.0.0.10:27017,10.0.0.11:27017,10.0.0.12:27017/?replicaSet=rs0",
            mongo_db_name: "necessi",
            bottom_scan_pos: "TAIL",
          }}
        >
          <Row gutter={16}>
            <Col span={10}>
              <Form.Item
                name="name"
                label="名称"
                rules={[{ required: true, message: "请输入工作站名称" }]}
              >
                <Input
                  style={{ width: "100%" }}
                  placeholder="请输入工作站名称"
                />
              </Form.Item>
            </Col>
            <Col span={10}>
              <Form.Item
                name="vip"
                label="VIP"
                rules={[
                  { required: true, message: "请输入VIP地址" },
                  {
                    validator: (_, value: string | undefined) => {
                      if (!value) {
                        return Promise.resolve();
                      }
                      const parts = value.split(".");
                      if (parts.length !== 4) {
                        return Promise.reject(
                          new Error("请输入合法的IPv4地址"),
                        );
                      }
                      const isValid = parts.every((part) => {
                        if (!/^\d+$/.test(part)) {
                          return false;
                        }
                        const num = Number(part);
                        return num >= 0 && num <= 255;
                      });
                      return isValid
                        ? Promise.resolve()
                        : Promise.reject(new Error("请输入合法的IPv4地址"));
                    },
                  },
                ]}
              >
                <Input style={{ width: "100%" }} placeholder="请输入VIP地址" />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={10}>
              <Form.Item
                name="vport"
                label="VPort"
                rules={[{ required: true, message: "请输入VPort" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入VPort"
                />
              </Form.Item>
            </Col>
            <Col span={10}>
              <Form.Item
                name="ros_domain_id"
                label="ROS_DOMAIN_ID"
                rules={[{ required: true, message: "请输入ROS_DOMAIN_ID" }]}
              >
                <InputNumber
                  min={0}
                  max={255}
                  style={{ width: "100%" }}
                  placeholder="请输入ROS_DOMAIN_ID"
                />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={10}>
              <Form.Item
                name="app_port"
                label="APP_PORT"
                rules={[{ required: true, message: "请输入APP_PORT" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入APP_PORT"
                />
              </Form.Item>
            </Col>
            <Col span={10}>
              <Form.Item
                name="backend_port"
                label="后端端口"
                rules={[{ required: true, message: "请输入后端端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入后端端口"
                />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={10}>
              <Form.Item
                name="mongo_db_name"
                label="MONGO_DB_NAME"
                rules={[{ required: true, message: "请输入MONGO_DB_NAME" }]}
              >
                <Input placeholder="请输入MONGO_DB_NAME" />
              </Form.Item>
            </Col>
            <Col span={10}>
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
          </Row>
          <Row gutter={16}>
            <Col span={20}>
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
            <Col span={23}>
              <Form.Item
                name="description"
                label="描述"
                rules={[{ required: false, message: "请输入工作站描述" }]}
              >
                <Input
                  style={{ width: "100%" }}
                  placeholder="请输入工作站描述"
                />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={23}>
              <Form.Item
                name="config_json"
                label="初始化参数 (JSON文本)"
                rules={[{ required: false }]}
              >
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
