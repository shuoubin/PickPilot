"use client";
import React, { useState } from "react";
import { Button, Modal, Space, Table, Upload, message } from "antd";
import type { TableColumnsType } from "antd";
import { UploadOutlined } from "@ant-design/icons";
import { useMutation } from "@tanstack/react-query";
import { publishModelToAgents } from "../api/MonitorAPI";
import type { PublishModelAgentResult } from "../types/model";

const MAX_MODEL_FILE_SIZE = 200 * 1024 * 1024;
const MODEL_FILE_SIZE_MESSAGE = "暂不支持超过200MB的文件下发";

const PublishModelComponent: React.FC = () => {
  const [open, setOpen] = useState(false);
  const [file, setFile] = useState<File | null>(null);
  const [lastResults, setLastResults] = useState<
    PublishModelAgentResult[] | null
  >(null);

  const mutation = useMutation({
    mutationFn: publishModelToAgents,
  });

  const handlePublish = async () => {
    if (!file) {
      message.warning("请选择模型文件");
      return;
    }
    if (file.size > MAX_MODEL_FILE_SIZE) {
      message.warning(MODEL_FILE_SIZE_MESSAGE);
      return;
    }
    try {
      const data = await mutation.mutateAsync({ file });
      setLastResults(data.results);
      const failures = data.results.filter((r) => !r.ok);
      if (failures.length === 0) {
        message.success("已全部下发成功");
      } else {
        message.warning(
          `部分服务器失败（${failures.length}/${data.results.length}）`,
        );
      }
    } catch (e: unknown) {
      message.error(e instanceof Error ? e.message : "发布失败");
    }
  };

  const resultColumns: TableColumnsType<PublishModelAgentResult> = [
    { title: "服务器 ID", dataIndex: "server_id", key: "s" },
    {
      title: "结果",
      key: "ok",
      render: (_: unknown, r: PublishModelAgentResult) =>
        r.ok ? "成功" : "失败",
    },
    { title: "消息", dataIndex: "message", key: "m" },
  ];

  return (
    <>
      <Button
        onClick={() => {
          setOpen(true);
          setLastResults(null);
        }}
        style={{ marginBottom: 16 }}
      >
        发布模型文件
      </Button>
      <Modal
        title="发布模型文件到在线服务器"
        open={open}
        footer={[
          <Button key="cancel" onClick={() => setOpen(false)}>
            关闭
          </Button>,
          <Button
            key="ok"
            type="primary"
            loading={mutation.isPending}
            onClick={() => void handlePublish()}
          >
            发布
          </Button>,
        ]}
        onCancel={() => setOpen(false)}
        width={720}
      >
        <Space direction="vertical" style={{ width: "100%" }} size="middle">
          <>实际上传仅针对在线服务器，离线会在结果中标为失败。</>
          <>{MODEL_FILE_SIZE_MESSAGE}</>
          <Upload
            maxCount={1}
            showUploadList={file ? true : false}
            beforeUpload={(f) => {
              if (f.size > MAX_MODEL_FILE_SIZE) {
                setFile(null);
                message.warning(MODEL_FILE_SIZE_MESSAGE);
                return Upload.LIST_IGNORE;
              }
              setFile(f);
              return false;
            }}
            onRemove={() => setFile(null)}
          >
            <Button icon={<UploadOutlined />}>选择文件</Button>
          </Upload>
          {lastResults && lastResults.length > 0 ? (
            <Table<PublishModelAgentResult>
              size="small"
              rowKey={(r) => r.server_id}
              columns={resultColumns}
              dataSource={lastResults}
              pagination={false}
            />
          ) : null}
        </Space>
      </Modal>
    </>
  );
};

export default PublishModelComponent;
