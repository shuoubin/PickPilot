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
  InputNumber,
  Row,
  Space,
} from "antd";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { createServer } from "../api/MonitorAPI";

const NewServerComponent: React.FC = () => {
  const queryClient = useQueryClient();
  const [open, setOpen] = useState(false);
  const [form] = Form.useForm();
  const mutation = useMutation({
    mutationFn: createServer,
    onSuccess: (data) => {
      console.log("创建服务器成功:", data);
    },
    onError: (error) => {
      console.error("创建服务器失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["serverData"] }),
  });

  const showDrawer = () => {
    setOpen(true);
  };

  const onClose = () => {
    setOpen(false);
  };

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
        title="添加一个服务器"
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
            <Button onClick={handleSubmit} type="primary">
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
                rules={[{ required: true, message: "请输入服务器名称" }]}
              >
                <Input
                  style={{ width: "100%" }}
                  placeholder="请输入服务器名称"
                />
              </Form.Item>
            </Col>
            <Col span={8}>
              <Form.Item
                name="ip"
                label="IP地址"
                rules={[{ required: true, message: "请输入服务器IP地址" }]}
              >
                <Input
                  style={{ width: "100%" }}
                  placeholder="请输入服务器IP地址"
                />
              </Form.Item>
            </Col>
            <Col span={5}>
              <Form.Item
                name="port"
                label="端口"
                rules={[{ required: true, message: "请输入服务器端口" }]}
              >
                <InputNumber
                  min={0}
                  max={65535}
                  style={{ width: "100%" }}
                  placeholder="请输入服务器端口"
                />
              </Form.Item>
            </Col>
          </Row>
          <Row gutter={16}>
            <Col span={23}>
              <Form.Item
                name="description"
                label="描述"
                rules={[{ required: false, message: "请输入服务器描述" }]}
              >
                <Input
                  style={{ width: "100%" }}
                  placeholder="请输入服务器描述"
                />
              </Form.Item>
            </Col>
          </Row>
        </Form>
      </Drawer>
    </>
  );
};

export default NewServerComponent;
