"use client";
import React, { useState } from "react";
import { PlusOutlined } from "@ant-design/icons";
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
} from "antd";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { createWorkstation } from "../api/MonitorAPI";
import type { ServerOption } from "../types/option";

interface NewWorkstationComponentProps {
  serverOptions: ServerOption[];
}

const NewWorkstationComponent: React.FC<NewWorkstationComponentProps> = ({
  serverOptions,
}) => {
  const queryClient = useQueryClient();
  const [open, setOpen] = useState(false);
  const [form] = Form.useForm();
  const mutation = useMutation({
    mutationFn: createWorkstation,
    onSuccess: (data) => {
      console.log("创建工作站成功:", data);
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
      const values = await form.validateFields();
      console.log("提交数据", values);
      mutation.mutate(values);
      // form.resetFields();
      // onClose();
    } catch (error) {
      console.error("验证失败" + error);
    }
  };

  return (
    <>
      <Button type="primary" onClick={showDrawer} icon={<PlusOutlined />}>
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
        <Form form={form} layout="vertical">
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
          </Row>
          <Row gutter={16}>
            <Col span={10}>
              <Form.Item
                name="watchdog_port"
                label="Watchdog端口"
                rules={[{ required: true, message: "请输入Watchdog端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入Watchdog端口"
                />
              </Form.Item>
            </Col>
            <Col span={10}>
              <Form.Item
                name="visualization_port"
                label="可视化端口"
                rules={[{ required: true, message: "请输入可视化端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入可视化端口"
                />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={10}>
              <Form.Item
                name="control_robot_server_port"
                label="机器人控制端口"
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
                name="control_plc_server_port"
                label="PLC控制端口"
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
            <Col span={10}>
              <Form.Item
                name="receive_weight_server_port"
                label="接收重量端口"
                rules={[{ required: true, message: "请输入接收重量端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入接收重量端口"
                />
              </Form.Item>
            </Col>
            <Col span={10}>
              <Form.Item
                name="send_weight_server_port"
                label="发送重量端口"
                rules={[{ required: true, message: "请输入发送重量端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入发送重量端口"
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
                name="serverId"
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
