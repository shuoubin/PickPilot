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
  Select,
  Space,
  InputNumber,
  message,
  Upload,
} from "antd";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { createWorkstation } from "../api/MonitorAPI";
import type { CreateWorkstationRequest } from "../types/workstation";
import { useMonitor } from "../context/MonitorContext";

interface NewWorkstationFormValues {
  name: string;
  description: string;
  server_id: string;
  ros_domain_id: number;
  app_port: number;
  watchdog_backend_port: number;
  visualization_backend_port: number;
  mongo_db_url: string;
  mongo_db_name: string;
  watchdog_robot_server_port: number;
  watchdog_plc_server_port: number;
  config_json?: string;
}

const NewWorkstationComponent: React.FC = () => {
  const { serverOptions, servers } = useMonitor();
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

  const handleChange = (value: string) => {
    console.log(`selected ${value}`);
  };

  const options: {
    value: string;
    label: string;
  }[] = [];
  serverOptions.forEach((value) => {
    options.push({ value: value.id, label: value.name });
  });

  const handleSubmit = async () => {
    try {
      const values: NewWorkstationFormValues = await form.validateFields();
      const selectedServer = servers.find((s) => s.id === values.server_id);
      const serverIp = selectedServer?.ip ?? "";
      const req: CreateWorkstationRequest = {
        name: values.name,
        description: values.description,
        server_id: values.server_id,
        app_link: `http://${serverIp}:${values.app_port}`,
        envs: [
          `ROS_DOMAIN_ID=${values.ros_domain_id}`,
          `APP_PORT=${values.app_port}`,
          `WATCHDOG_BACKEND_PORT=${values.watchdog_backend_port}`,
          `VISUALIZATION_BACKEND_PORT=${values.visualization_backend_port}`,
          `MONGO_DB_URL=${values.mongo_db_url}`,
          `MONGO_DB_NAME=${values.mongo_db_name}`,
        ],
        params: [
          {
            node_name: "watchdog_node",
            key: "backend_port",
            value: values.watchdog_backend_port.toString(),
            type: 2,
          },
          {
            node_name: "visualization_node",
            key: "backend_port",
            value: values.visualization_backend_port.toString(),
            type: 2,
          },
          {
            node_name: "watchdog_node",
            key: "robot_server_port",
            value: values.watchdog_robot_server_port.toString(),
            type: 2,
          },
          {
            node_name: "watchdog_node",
            key: "plc_server_port",
            value: values.watchdog_plc_server_port.toString(),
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
            ros_domain_id: 200,
            app_port: 5000,
            watchdog_backend_port: 18010,
            visualization_backend_port: 18011,
            mongo_db_url:
              "mongodb://10.0.0.10:27017,10.0.0.11:27017,10.0.0.12:27017/?replicaSet=rs0",
            mongo_db_name: "necessi",
            watchdog_robot_server_port: 9810,
            watchdog_plc_server_port: 9811,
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
                name="watchdog_backend_port"
                label="Watchdog 后端端口"
                rules={[{ required: true, message: "请输入Watchdog 后端端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入Watchdog 后端端口"
                />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={10}>
              <Form.Item
                name="visualization_backend_port"
                label="Visualization 后端端口"
                rules={[
                  { required: true, message: "请输入Visualization 后端端口" },
                ]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入Visualization 后端端口"
                />
              </Form.Item>
            </Col>
            <Col span={10}>
              <Form.Item
                name="mongo_db_name"
                label="MONGO_DB_NAME"
                rules={[{ required: true, message: "请输入MONGO_DB_NAME" }]}
              >
                <Input placeholder="请输入MONGO_DB_NAME" />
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
            <Col span={10}>
              <Form.Item
                name="watchdog_robot_server_port"
                label="Watchdog 机器人控制端口"
                rules={[{ required: true, message: "请输入机器人控制端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入机器人控制端口"
                />
              </Form.Item>
            </Col>
            <Col span={10}>
              <Form.Item
                name="watchdog_plc_server_port"
                label="Watchdog PLC控制端口"
                rules={[{ required: true, message: "请输入PLC控制端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入PLC控制端口"
                />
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
          <Row gutter={16}>
            <Col span={23}>
              <Form.Item
                name="server_id"
                label="服务器"
                rules={[{ required: true, message: "请选择服务器" }]}
              >
                <Select
                  style={{ width: 200 }}
                  onChange={handleChange}
                  options={options}
                />
              </Form.Item>
            </Col>
          </Row>
        </Form>
      </Drawer>
    </>
  );
};

export default NewWorkstationComponent;
